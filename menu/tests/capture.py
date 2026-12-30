#!/usr/bin/env python3
"""Runs the real Wii Menu, or MeNeWii, in Dolphin with scripted remote input and keeps every
frame and the sound. Used to compare the two. Pictures that stay the same are kept too, so frame n is always the same moment of the sound.

  capture.py <Wii folder> <script> <out folder> [--dol menu.dol] [--set IPL.LNG=3 ...] [--speed 1.0] [--disc gc.iso] [--sd folder] [--keep-sd image]
  --disc is in the drive from the start (disc/make.py builds two of our own); the script line "eject" takes it out
  --set changes console settings: IPL.LNG language (0 ja 1 en 2 de 3 fr 4 es 5 it 6 nl 9 ko), IPL.AR 1 for 16:9

Time in scripts is the console's own time, counted in frames, so results do not depend on the
computer's speed. Script lines:  wait <seconds> | until <frame> | point <x> <y> (pixels in the 640 x 456 picture) | aim off | press <button> [seconds]
               hold <button> | release <button> | move <x> <y> <seconds> | mark <name> | eject
Works on a throw-away copy of the Wii folder. macOS only."""
import argparse, os, shutil, signal, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.environ.get("DOLPHIN_APP", os.path.join(HERE, "../../dolphin.nosync/Dolphin.app"))
BTN = {"a": "A", "b": "B", "1": "X", "2": "Y", "home": "START", "+": "R", "-": "L", "up": "D_UP", "down": "D_DOWN", "left": "D_LEFT", "right": "D_RIGHT"}

def ini(path, sections):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        for s, kv in sections.items():
            f.write(f"[{s}]\n" + "".join(f"{k} = {v}\n" for k, v in kv.items()))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("nand"); ap.add_argument("script"); ap.add_argument("out")
    ap.add_argument("--dol"); ap.add_argument("--disc"); ap.add_argument("--sd"); ap.add_argument("--keep-sd")   # a folder the SD card starts with; a file to keep its image in
    ap.add_argument("--log", nargs="*", default=[]); ap.add_argument("--xfb-ram", action="store_true");   # also shows what a program writes straight to the screen buffer
    ap.add_argument("--set", nargs="*", default=[]); ap.add_argument("--speed", default="0")                          # 0 = as fast as possible
    ap.add_argument("--patience", type=float, default=25)        # seconds without a new frame before giving up
    ap.add_argument("--rtc", default="0x6950d5b0"); ap.add_argument("--no-frames", action="store_true"); ap.add_argument("--keep-nand")
    a = ap.parse_args()
    if os.path.exists(a.out): sys.exit(f"{a.out} already exists")
    t = tempfile.mkdtemp(prefix="menewii-cap.")
    u = os.path.join(t, "user")
    subprocess.run(["cp", "-Rc", os.path.abspath(a.nand), os.path.join(t, "Wii")], check=True)
    os.makedirs(u + "/Pipes"); os.rename(t + "/Wii", u + "/Wii"); os.mkfifo(u + "/Pipes/wm"); os.mkfifo(u + "/Pipes/hk")
    subprocess.run([sys.executable, os.path.join(HERE, "sysconf.py"), u + "/Wii", "IPL.CD=1", "IPL.CD2=1", "IPL.AR=0"] + a.set, check=True)       # already set up, 4:3
    disc = {"DefaultISO": os.path.abspath(a.disc)} if a.disc else {}
    ini(u + "/Config/Dolphin.ini", {
        "Analytics": {"PermissionAsked": True, "Enabled": False}, "AutoUpdate": {"UpdateTrack": ""},
        "Core": {"WiiSDCard": bool(a.dol), "WiiSDCardEnableFolderSync": bool(a.dol), "WiiSDCardAllowWrites": True, "EmulationSpeed": a.speed, "WiimoteEnableSpeaker": False,
                 "EnableCustomRTC": True, "CustomRTCValue": a.rtc, "GFXBackend": "Metal", "SIDevice0": 0, **disc},
        "Interface": {"UsePanicHandlers": False, "ConfirmStop": False, "OnScreenDisplayMessages": False, "PauseOnFocusLost": False},
        "Display": {"RenderWindowWidth": 320, "RenderWindowHeight": 240, "RenderToMain": False, "Fullscreen": False, "KeepWindowOnTop": False},
        "Input": {"BackgroundInput": True}, "Movie": {"DumpFrames": not a.no_frames, "DumpFramesSilent": True},
        "DSP": {"Backend": "No Audio Output", "DumpAudio": True, "DumpAudioSilent": True, "Volume": 100}})
    if a.sd: shutil.copytree(a.sd, u + "/Load/WiiSDSync")
    ini(u + "/Config/GFX.ini", {"Settings": {"InternalResolution": 1, "DumpFramesAsImages": True, "FrameDumpsResolutionType": 2, "MSAA": 1, "ShaderCompilationMode": 0, "WaitForShadersBeforeStarting": True, "PNGCompressionLevel": 1},
                                "Hacks": {"EFBToTextureEnable": False, "XFBToTextureEnable": not a.xfb_ram, "ImmediateXFBEnable": False, "SkipDuplicateXFBs": False}, "Hardware": {"VSync": False}})
    ir = {"Up": "`Axis MAIN Y +`", "Down": "`Axis MAIN Y -`", "Left": "`Axis MAIN X -`", "Right": "`Axis MAIN X +`"}
    wm = {"Device": "Pipe/0/wm", "Source": 1, "Extension": "None", "Buttons/A": "`Button A`", "Buttons/B": "`Button B`", "Buttons/1": "`Button X`", "Buttons/2": "`Button Y`",
          "Buttons/Home": "`Button START`", "Buttons/+": "`Button R`", "Buttons/-": "`Button L`", "D-Pad/Up": "`Button D_UP`", "D-Pad/Down": "`Button D_DOWN`",
          "D-Pad/Left": "`Button D_LEFT`", "D-Pad/Right": "`Button D_RIGHT`", "IR/Hide": "`Button Z`", "Options/Speaker Pan": 0}
    wm.update({f"IR/{k}": v for k, v in ir.items()})
    if a.log:                                           # Dolphin's own log, e.g. --log IOS_DI IOS_ES DVD
        ini(u + "/Config/Logger.ini", {"Options": {"Verbosity": 4, "WriteToFile": True}, "Logs": {n: True for n in a.log}})
    ini(u + "/Config/Hotkeys.ini", {"Hotkeys": {"Device": "Pipe/0/hk", "General/Eject Disc": "`Button A`"}})       # a second pipe, for Dolphin itself
    ini(u + "/Config/WiimoteNew.ini", {"Wiimote1": wm, "Wiimote2": {"Source": 0}, "Wiimote3": {"Source": 0}, "Wiimote4": {"Source": 0}, "BalanceBoard": {"Source": 0}})
    args = ["-u", u, "-b"] + (["-e", os.path.abspath(a.dol)] if a.dol else ["-n", "0000000100000002"])
    subprocess.run(["open", "-n", "-g", "-j", "-a", os.path.abspath(APP), "--args"] + args, check=True)
    pid = None
    def alive():
        r = subprocess.run(["pgrep", "-f", u], capture_output=True, text=True).stdout.split()
        return [int(x) for x in r if int(x) != os.getpid()]
    for _ in range(100):
        p = alive()
        if p: pid = p[0]; break
        time.sleep(0.1)
    if not pid: shutil.rmtree(t); sys.exit("Dolphin did not start")
    log = []
    try:
        fd = None
        for _ in range(300):                          # opens once Dolphin reads the pipe
            try: fd = os.open(u + "/Pipes/wm", os.O_WRONLY | os.O_NONBLOCK); break
            except OSError: time.sleep(0.1)
        if fd is None: raise SystemExit("Dolphin never opened the input pipe")
        say = lambda s: os.write(fd, (s + "\n").encode())
        hk = [None]
        def hotkey(button):
            for _ in range(100):
                if hk[0] is not None: break
                try: hk[0] = os.open(u + "/Pipes/hk", os.O_WRONLY | os.O_NONBLOCK)
                except OSError: time.sleep(0.1)
            if hk[0] is None: raise SystemExit("Dolphin never opened the second pipe")
            os.write(hk[0], f"PRESS {button}\n".encode()); sleep(0.3); os.write(hk[0], f"RELEASE {button}\n".encode())
        count = [0]
        def frames():
            while os.path.exists(f"{u}/Dump/Frames/framedump_{count[0] + 1}.png"): count[0] += 1
            return count[0]
        def sleep(sec):
            goal, last, since = frames() + sec * 60, -1, time.time()
            while frames() < goal:
                if count[0] != last: last, since = count[0], time.time()
                elif time.time() - since > a.patience or not alive(): raise SystemExit(f"stuck at frame {last}")
                time.sleep(0.001)
        pos = [320.0, 183.0]
        def point(x, y): pos[:] = [x, y]; say(f"SET MAIN {((x - 320) / 350 + 1) / 2:.4f} {((183 - y) / 293 + 1) / 2:.4f}")
        point(320, 183)
        for line in open(a.script):
            w = line.split("#")[0].split()
            if not w: continue
            log.append(f"{frames()} {' '.join(w)}")
            if w[0] == "wait": sleep(float(w[1]))
            elif w[0] == "until":                     # number of frames shown so far
                sleep((int(w[1]) - frames()) / 60)
            elif w[0] == "point": say("RELEASE Z"); point(float(w[1]), float(w[2]))
            elif w[0] == "aim": say("PRESS Z")
            elif w[0] == "eject": hotkey("A")
            elif w[0] == "press": say("PRESS " + BTN[w[1]]); sleep(float(w[2]) if len(w) > 2 else 0.12); say("RELEASE " + BTN[w[1]])
            elif w[0] == "hold": say("PRESS " + BTN[w[1]])
            elif w[0] == "release": say("RELEASE " + BTN[w[1]])
            elif w[0] == "move":
                x0, y0, x1, y1, d = pos[0], pos[1], float(w[1]), float(w[2]), float(w[3]); n = max(1, int(d * 60))
                for i in range(1, n + 1): point(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n); sleep(d / n)
            if not alive(): log.append("Dolphin has stopped"); break
    except SystemExit as e: log.append(str(e)); print(e)
    finally:
        for p in alive(): os.kill(p, signal.SIGTERM)
        for _ in range(50):
            if not alive(): break
            time.sleep(0.1)
        for p in alive(): os.kill(p, signal.SIGKILL)
    os.makedirs(a.out)
    if os.path.isdir(u + "/Dump"): os.rename(u + "/Dump", a.out + "/dump") if os.stat(u).st_dev == os.stat(a.out).st_dev else shutil.move(u + "/Dump", a.out + "/dump")
    if os.path.isdir(u + "/Logs"): shutil.move(u + "/Logs", a.out + "/logs")
    if a.keep_nand: shutil.move(u + "/Wii", a.keep_nand)
    if a.keep_sd and os.path.isfile(u + "/Load/WiiSD.raw"): shutil.move(u + "/Load/WiiSD.raw", a.keep_sd)
    open(a.out + "/events.txt", "w").write("\n".join(log) + "\n")
    shutil.rmtree(t)
    d = a.out + "/dump/Frames"
    print(f"{len(os.listdir(d)) if os.path.isdir(d) else 0} frames, sound: {os.listdir(a.out + '/dump/Audio') if os.path.isdir(a.out + '/dump/Audio') else None}")

main()
