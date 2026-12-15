"""Run the linked plugin in Unicorn with a virtual clock, files and power driver.

Usage: python3 tests/psp_smoke.py path/to/gochargelimit.elf [installed-go.ini]
Set CHARGE_PRX to test the packaged module with the matching ELF symbols.
No PSP or real battery calls. The optional INI is read only.
"""
from pathlib import Path
import os
import struct
import subprocess
import sys
import unicorn as uc
from unicorn import mips_const as m

elf = Path(sys.argv[1])
image = Path(os.environ.get("CHARGE_PRX", str(elf)))
raw = image.read_bytes()
assert raw[:4] == b"\x7fELF" and raw[24:28] == elf.read_bytes()[24:28]
print("Testing:", image)
symbols = subprocess.check_output(["psp-nm", str(elf)], text=True)
sym = {name: int(a, 16) for a, kind, name in
       (row.split() for row in symbols.splitlines() if len(row.split()) == 3)}
regs = [getattr(m, "UC_MIPS_REG_%d" % i) for i in range(32)]
EF = "ef0:/seplugins/gochargelimit/"
MS = "ms0:" + EF[4:]
PRX = "gochargelimit.prx"
INI = "gochargelimit.ini"
LOG = "gochargelimit.log"
ON = b"limit_percent=80\nresume_percent=75\nconfirmation_samples=2\npoll_seconds=30\nlogging=1\n"
OFF = ON.replace(b"logging=1", b"logging=0")
HIGH = (1, 1, 1, -1, 4050)
LOW = (1, 1, 0, 100, 3950)
BAD = (1, -1, 1, 90, 4050)
PAUSE, RESUME = 0x166922EC, 0xDD3D4DAC
FW660, FW661 = 0x06060010, 0x06060110
CALLS = {PAUSE: 0x20000, RESUME: 0x20010}
RETURN = 0x30000


class Run:
    def __init__(self, root=MS, loader=MS, model=3, fw=FW660, mode=0x100,
                 files=None, samples=(HIGH, HIGH, HIGH), error="", permit_fail=0,
                 stop=None, accepted=True, patch=False):
        self.files = dict(files if files is not None else {root+INI: ON})
        original = self.files.copy()
        self.io, self.actions, self.readings, self.times = [], [], [], []
        self.seconds = self.position = 0
        self.entry = None
        self.holds = 0
        self.permit_fail = permit_fail
        cpu = uc.Uc(uc.UC_ARCH_MIPS, uc.UC_MODE_MIPS32 | uc.UC_MODE_LITTLE_ENDIAN)
        cpu.mem_map(0, 0x50000)
        phoff = struct.unpack_from("<I", raw, 28)[0]
        stride, count = struct.unpack_from("<HH", raw, 42)
        for i in range(count):
            kind, offset, addr, _, size = struct.unpack_from("<5I", raw, phoff+i*stride)
            if kind == 1:
                data = raw[offset:offset+size]
                if patch:
                    data = data.replace(b"ms0:", b"ef0:")
                cpu.mem_write(addr, data)

        def string(addr):
            return bytes(cpu.mem_read(addr, 1100)).split(b"\0", 1)[0]

        def service(name, a, b, c):
            if name == "memset":
                cpu.mem_write(a, bytes([b & 255])*c)
                return a
            if name == "strcpy":
                cpu.mem_write(a, string(b)+b"\0")
                return a
            if name == "strchr":
                index = (string(a)+b"\0").find(bytes([b & 255]))
                return a+index if index >= 0 else 0
            if name == "strcmp":
                return int(string(a) != string(b))
            if name == "sceKernelGetModel":
                return model
            if name == "sceKernelDevkitVersion":
                return fw
            if name in ("sceKernelInitKeyConfig", "sceKernelApplicationType"):
                return mode
            if name == "sceKernelCreateThread":
                if error == "create":
                    return -1
                self.entry = b
                return 42
            if name in ("sceKernelStartThread", "sceKernelWaitThreadEnd", "sceKernelDeleteThread"):
                assert a == 42
                if name == "sceKernelStartThread" and error == "start":
                    return -1
                if name == "sceKernelDeleteThread":
                    self.entry = None
                return 0
            if name == "sceKernelDelayThread":
                assert a == 1000000
                self.seconds += 1
                if self.seconds >= (stop if stop is not None else 10+30*len(samples)):
                    cpu.mem_write(sym["g_stop_requested"], struct.pack("<I", 1))
                return 0
            if name == "sceRtcGetCurrentClockLocalTime":
                return -1
            if name in ("sceIoGetstat", "sceIoOpen"):
                key = string(a).decode()
                self.io.append(key)
                assert self.seconds >= 10
                if name == "sceIoGetstat":
                    if error == "stat" and key == EF+INI:
                        return -5
                    if key not in self.files:
                        return 0x80010002
                    attr = 16 if error == "directory" and key == EF+INI else 0
                    cpu.mem_write(b, struct.pack("<IIQ", 0, attr, len(self.files[key]))+bytes(72))
                    return 0
                if b & 2:
                    assert key == root+LOG and b & 0x200 and b & 0x100
                    return 4
                assert key == root+INI and b == 1, key
                return -1 if error == "open" else 3
            if name == "sceIoRead":
                assert a == 3
                if self.position and error == "read":
                    return -5
                data = self.files[root+INI][self.position:self.position+min(c, 23)]
                if data:
                    cpu.mem_write(b, data)
                self.position += len(data)
                return len(data)
            if name == "sceIoClose":
                return -5 if error == "close" and a == 3 else 0
            if name == "sceIoWrite":
                assert a == 4
                self.files[root+LOG] = self.files.get(root+LOG, b"")+bytes(cpu.mem_read(b, c))
                assert len(self.files[root+LOG]) <= 32768
                return c
            if name == "sctrlHENFindFunction":
                assert string(a) == b"scePower_Service" and string(b) == b"scePower_driver"
                if error == "missing" and c == RESUME:
                    return 0
                return CALLS[PAUSE] if error == "aliased" else CALLS[c]
            if name in CALLS:
                self.actions.append((self.seconds, name))
                if name == PAUSE:
                    assert self.holds == 0, "stacked firmware holds"
                    if error == "forbid":
                        return -1
                    self.holds += 1
                else:
                    assert self.holds == 1, "released an unowned hold"
                    if self.permit_fail:
                        self.permit_fail -= 1
                        return -1
                    self.holds -= 1
                return 0
            fields = ["scePowerIsBatteryExist", "scePowerIsPowerOnline",
                      "scePowerIsBatteryCharging", "scePowerGetBatteryLifePercent",
                      "scePowerGetBatteryVolt"]
            if name in fields:
                if name == fields[0]:
                    self.times.append(self.seconds)
                    self.readings.append(samples[len(self.readings)])
                return self.readings[-1][fields.index(name)]
            raise AssertionError(name)

        def hook(cpu, pc, size, name):
            ret = service(name, *(cpu.reg_read(regs[i]) for i in (4, 5, 6)))
            cpu.reg_write(regs[2], ret & 0xffffffff)
            cpu.reg_write(m.UC_MIPS_REG_PC, cpu.reg_read(regs[31]))

        hooks = {a: name for name, a in sym.items() if name.startswith("sce") or
                 name in ("sctrlHENFindFunction", "strcpy", "strchr", "memset", "strcmp")}
        hooks.update({v: k for k, v in CALLS.items()})
        for addr, name in hooks.items():
            cpu.hook_add(uc.UC_HOOK_CODE, hook, name, begin=addr, end=addr)

        def run(addr, a=0, b=0):
            for r, value in [(4,a), (5,b), (28,sym["_gp"]), (29,0x48000), (31,RETURN)]:
                cpu.reg_write(regs[r], value)
            cpu.emu_start(addr, RETURN, count=500000)
            assert cpu.reg_read(m.UC_MIPS_REG_PC) == RETURN
            return cpu.reg_read(regs[2])

        arg = (loader+PRX).encode()+b"\0" if loader else b""
        if arg:
            cpu.mem_write(0x10000, arg)
        result = run(sym["module_start"], len(arg), 0x10000 if arg else 0)
        assert not self.io and not self.readings and self.seconds == 0
        assert (result == 0) == accepted
        if not accepted:
            assert self.entry is None
            return
        assert self.entry == sym["worker_thread"]
        cpu.mem_write(0x10000, b"?"*len(arg)+b"\0")
        assert run(self.entry) == 0
        assert run(sym["module_stop"]) == 0
        assert self.holds == 0
        assert {k:v for k,v in self.files.items() if k != root+LOG} == {
            k:v for k,v in original.items() if k != root+LOG}
        self.log = self.files.get(root+LOG, b"")


def check():
    for model in (0, 1, 2, 3, 4, 6, 8, 10):
        for fw in (FW660, FW661):
            root = EF if model == 4 else MS
            case = Run(model=model, fw=fw, root=root, loader=root,
                       samples=[HIGH]*6+[LOW]*3)
            assert case.actions == [(40, PAUSE), (220, RESUME)]
            assert case.times == list(range(10, 251, 30))
            assert b"after pause" in case.log and b"after resume" in case.log
    for opts in [dict(model=m) for m in (-1, 5, 7, 9, 11)] + [
        dict(fw=0x06030910), dict(mode=0x200), dict(mode=0x300),
        dict(mode=0x110), dict(mode=0x400), dict(loader=EF), dict(loader="x:"),
        dict(loader=MS+"../"), dict(loader=MS+"a"*260+"/")]:
        Run(accepted=False, **opts)
    print("8 model IDs x 6.60/6.61, XMB gating, unsupported modes, paths and models passed")
    for loader in (MS, EF):
        for mask in range(4):
            files = {path+INI: ON for i,path in enumerate((EF,MS)) if mask & (1<<i)}
            target = EF if mask & 1 else MS
            if mask == 3:
                files[MS+INI] = OFF
            case = Run(root=target, model=4, loader=loader, files=files, patch=(loader==EF))
            if mask:
                assert (target+LOG in case.files and case.actions == [(40, PAUSE), (100, RESUME)])
                assert set(case.files) == set(files)|{target+LOG}
                if mask & 1:
                    assert MS+INI not in case.io
            else:
                assert not case.actions and not case.files
        for error in ("stat", "directory", "open", "read", "close"):
            case = Run(model=4, root=EF, loader=loader, files={MS+INI:ON,EF+INI:ON}, error=error)
            assert not case.readings and not case.actions and not case.log and MS+INI not in case.io
        case = Run(model=4, root=EF, loader=loader, files={MS+INI:ON,EF+INI:OFF})
        assert not case.log and case.actions and EF+LOG not in case.io
    for model,loader,root in [(0,None,MS),(4,None,EF),(3,"MS0:/custom/","ms0:/custom/"),
                              (4,"ms0:/custom/","ef0:/custom/")]:
        case = Run(root=root, loader=loader, model=model)
        assert case.actions and case.log
    case = Run(files={MS+INI:ON, EF+INI:OFF})
    assert EF+INI not in case.io and case.log
    print("Both Go loaders, internal/card/both/neither, disabled logs, I/O errors, custom and local paths passed")
    for bad in (b"", b"# comment\n", b"limit_percent=80\n", b"resume_percent=75\n",
                ON+b"logging=0\n", ON+b"unknown=42\n", ON+b"\0", ON+b"\rignored", ON+b"#"*990,
                ON.replace(b"80",b"93"), ON.replace(b"75",b"78"), ON.replace(b"30",b"9"),
                ON.replace(b"30",b"999999999"), ON.replace(b"=2",b"=1"), ON.replace(b"=1",b"=3")):
        case = Run(root=EF, model=4, files={EF+INI:bad, MS+INI:ON})
        assert not case.actions and not case.readings and not case.log and MS+INI not in case.io
    case = Run(files={MS+INI:b"\xef\xbb\xbf# label=ignored\r\n \r\n"+ON.replace(b"=",b" = ").replace(b"\n",b"\r\n")})
    assert case.actions
    case = Run(files={MS+INI:ON,MS+LOG:b"x"*32767})
    assert case.log == b"x"*32767 and case.actions
    for error in ("missing","aliased"):
        case = Run(error=error)
        assert not case.actions and not case.readings and b"unavailable" in case.log
    case = Run(samples=[HIGH,BAD,HIGH,HIGH,BAD,BAD,BAD])
    assert case.actions == [(100,PAUSE),(190,RESUME)]
    case = Run(samples=[HIGH,HIGH,BAD,BAD,BAD], permit_fail=1)
    assert case.actions == [(40,PAUSE),(130,RESUME),(160,RESUME)]
    assert Run(stop=5).io == []
    for error in ("create", "start"):
        Run(error=error, accepted=False)
    no_pause = Run(samples=[LOW]*8)
    assert b"follow-up sample" in no_pause.log and len(no_pause.log.splitlines()) == 3
    assert not no_pause.actions
    case = Run(permit_fail=1)
    assert case.actions == [(40,PAUSE),(100,RESUME),(100,RESUME)]
    assert b"stop fallback" in case.log
    case = Run(error="forbid")
    assert case.actions == [(40,PAUSE)] and b"pause request failed" in case.log
    print("Strict settings, log bound, missing symbols, stale status, gate errors, stop, retry and recovery passed")
    template = (Path(__file__).resolve().parents[1]/INI).read_bytes()
    case = Run(model=0, files={MS+INI:template})
    assert case.actions == [(40,PAUSE),(100,RESUME)] and not case.log
    case = Run(model=3, files={MS+INI:template.replace(b"logging=0",b"logging=1")},
               samples=[HIGH,HIGH,(1,1,0,85,4020),LOW,LOW,LOW])
    assert case.actions == [(40,PAUSE),(130,RESUME)]
    assert b"after pause percent=85 voltage_mv=4020 online=1 charging=0" in case.log
    print("Default card settings and logged 3000 test configuration passed")
    if len(sys.argv)>2:
        saved = Path(sys.argv[2]).read_bytes()
        hi = (1,1,1,1,3990)
        lo = (1,1,0,95,3920)
        case = Run(root=EF, loader=MS, model=4, files={EF+INI:saved}, samples=[hi,hi,lo,lo,lo])
        assert case.actions == [(40,PAUSE),(100,RESUME)] and b"stop_voltage_mv=3990" in case.log
        print("Installed Go 77/72 settings reproduced 3990/3920 mV in simulation")


if __name__ == "__main__":
    check()
