#!/usr/bin/env python3
"""Real APK UI smoke: rendered menus/portraits/HUD, pause and background/resume.

Requires adb and Pillow. Input injection and frame changes are recorded; these
pixel checks do not establish gameplay parity, physical ARM64 QA, multitouch,
audio-output quality or performance/latency. APK signing uses a separate QA key.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import re
import subprocess
import time
import traceback
import zipfile
import xml.etree.ElementTree as ET
from pathlib import Path
from PIL import Image, ImageChops, ImageStat
from android_icons import verify as verify_icons

PACKAGE = "com.smellsliketech.ruadeaco"
COMPONENT = PACKAGE + "/.MainActivity"
FIGHTERS = ["guto-barba", "rafa-mare", "noir-reflexo", "astro-riso", "dante-sinal", "leo-violeta"]


class AndroidQA:
    def __init__(self, output: Path, serial: str | None):
        self.output = output
        output.mkdir(parents=True, exist_ok=True)
        self.prefix = ["adb"] + (["-s", serial] if serial else [])
        self.trace: list[dict] = []
        self.captures: list[dict] = []
        self.width, self.height = 1280, 720

    def adb(self, *args: str, check: bool = True, timeout: int = 45) -> bytes:
        result = subprocess.run(self.prefix + list(args), capture_output=True, timeout=timeout)
        self.trace.append({"command": list(args), "returncode": result.returncode})
        if check and result.returncode:
            raise AssertionError(f"adb {args[0]} failed: {result.stderr.decode(errors='replace')}")
        return result.stdout

    def shell(self, *args: str, **kwargs) -> str:
        return self.adb("shell", *args, **kwargs).decode("utf-8", errors="replace")

    def point(self, x: float, y: float) -> tuple[str, str]:
        scale = min(self.width / 640, self.height / 360)
        return (str(round((self.width - 640 * scale) / 2 + x * scale)),
                str(round((self.height - 360 * scale) / 2 + y * scale)))

    def tap(self, x: float, y: float, wait: float = 0.65):
        # adb's zero-duration tap can put down/up in a single rendered frame.
        # Use a stationary human-length touch, retaining all visual assertions.
        point = self.point(x, y)
        self.shell("input", "swipe", *point, *point, "400")
        time.sleep(wait)

    def hold(self, x: float, y: float, milliseconds: int):
        point = self.point(x, y)
        self.shell("input", "swipe", *point, *point, str(milliseconds))
        time.sleep(0.3)

    def image(self) -> Image.Image:
        image = Image.open(io.BytesIO(self.adb("exec-out", "screencap", "-p"))).convert("RGB")
        self.width, self.height = image.size
        assert self.width > self.height, f"Expected landscape, got {image.size}"
        return image

    @staticmethod
    def logical(image: Image.Image) -> Image.Image:
        scale = min(image.width / 640, image.height / 360)
        left, top = (image.width - 640 * scale) / 2, (image.height - 360 * scale) / 2
        return image.crop((round(left), round(top), round(left + 640 * scale), round(top + 360 * scale))).resize((640, 360), Image.Resampling.NEAREST)

    def capture(self, name: str) -> Image.Image:
        image = self.image()
        logical = self.logical(image)
        target = self.output / (name + ".png")
        image.save(target)
        self.captures.append({"file": target.name, "bytes": target.stat().st_size,
                              "sha256": hashlib.sha256(target.read_bytes()).hexdigest(),
                              "width": image.width, "height": image.height})
        self.assert_rendered(logical)
        self.assert_alive()
        return logical

    @staticmethod
    def assert_rendered(image: Image.Image):
        sample = image.resize((160, 90))
        nonblack = sum(max(pixel) > 25 for pixel in sample.getdata()) / (160 * 90)
        assert nonblack > 0.08, f"Black/empty frame: {nonblack:.3f} visible pixels"
        assert max(ImageStat.Stat(sample).stddev) > 10, "Uniform frame instead of rendered frontend"

    def assert_alive(self) -> str:
        pid = self.shell("pidof", PACKAGE, check=False).strip()
        assert pid, "Native game process exited"
        return pid

    @staticmethod
    def cyan_fraction(image: Image.Image, box: tuple[int, int, int, int]) -> float:
        pixels = list(image.crop(box).getdata())
        return sum(r < 120 and g > 140 and b > 150 for r, g, b in pixels) / len(pixels)

    def assert_match(self, image: Image.Image):
        assert self.cyan_fraction(image, (24, 22, 220, 29)) > 0.35, "P1 life HUD absent; match did not open"
        pixels = list(image.crop((420, 22, 610, 29)).getdata())
        assert sum(r > 150 and g < 140 and b > 60 for r, g, b in pixels) / len(pixels) > 0.3, "P2 life HUD absent"

    def assert_pause(self, image: Image.Image, expected: bool):
        fraction = self.cyan_fraction(image, (140, 92, 142, 272))
        assert (fraction > 0.55) == expected, f"Pause overlay expected={expected}, cyan border fraction={fraction:.3f}"

    def wait_menu(self):
        deadline = time.monotonic() + 50
        onboarding_checks = 0
        while time.monotonic() < deadline:
            pid = self.assert_alive()
            try:
                image = self.logical(self.image())
                self.assert_rendered(image)
                box=(335,200,337,238)
                pixels=list(image.crop(box).getdata())
                selected=sum(r>150 and g>140 and b<150 for r,g,b in pixels)/len(pixels)
                if max(self.cyan_fraction(image,box),selected) > 0.3:
                    # Android can briefly present the previous process's menu
                    # while the new NativeActivity still loads its assets.
                    # Require the current PID to acknowledge its main loop.
                    log=self.adb("logcat","-d","--pid",pid,"-s","raylib:I","*:S").decode(errors="replace")
                    assert re.findall(r"RDA_SCREEN: (\d+)",log)[-1:] == ["0"], "Current native process has not entered the menu"
                    geometry=re.findall(r"SLT_BUFFER_GEOMETRY: (\d+) x (\d+) result=(-?\d+)",log)
                    assert geometry and int(geometry[-1][0])>1 and int(geometry[-1][1])>1 and geometry[-1][2]=="0", "Physical buffer geometry was not applied"
                    assert f"SLT_PHYSICAL_RENDER_SIZE: {self.width} x {self.height}" in log, "Framebuffer dimensions differ from the presented surface"
                    return
            except (AssertionError, OSError):
                pass
            if onboarding_checks < 3:
                self.dismiss_fullscreen_hint()
                onboarding_checks += 1
            time.sleep(1)
        raise AssertionError("Rendered main menu did not appear within 50 seconds")

    def dismiss_fullscreen_hint(self):
        """Only dismiss an identified Android SystemUI onboarding button by its bounds."""
        try:
            self.shell("uiautomator", "dump", "/sdcard/rda-qa-window.xml", timeout=15)
            xml = self.adb("exec-out", "cat", "/sdcard/rda-qa-window.xml", timeout=15)
            tree = ET.fromstring(xml)
        except (ET.ParseError, subprocess.TimeoutExpired, AssertionError):
            return
        for node in tree.iter("node"):
            if node.get("package") != "com.android.systemui":
                continue
            text = (node.get("text", "") or node.get("content-desc", "")).strip().lower()
            if text not in {"got it", "ok", "entendi"}:
                continue
            match = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", node.get("bounds", ""))
            if not match:
                continue
            x1, y1, x2, y2 = map(int, match.groups())
            if x2 <= x1 or y2 <= y1:
                continue
            self.shell("input", "tap", str((x1 + x2) // 2), str((y1 + y2) // 2))
            self.trace.append({"uiAction": "dismiss-known-fullscreen-hint", "package": node.get("package"), "text": text, "bounds": node.get("bounds")})
            time.sleep(0.4)
            return

    def settings_check(self, prefix: str):
        def marks(pattern):
            log = self.adb("logcat", "-d", "-s", "raylib:I", "*:S").decode(errors="replace")
            return len(re.findall(pattern, log))

        def action_confirmed(action, pattern, description):
            before = marks(pattern)
            action()
            deadline = time.monotonic() + 12
            while time.monotonic() < deadline:
                if marks(pattern) > before:
                    return
                time.sleep(0.25)
            raise AssertionError(description + ": no new native acknowledgement after one gesture")

        action_confirmed(lambda: self.tap(184, 276), r"SLT_SETTINGS: opened mobile=1", "Open settings")
        def option(x, y): self.tap(x * 2 / 3, y * 2 / 3)
        for tab in range(5):
            option(114 + 184 * tab, 108)
            self.capture(prefix + f"settings-{tab}")
        action_confirmed(lambda: option(298, 108), r"SLT_SETTINGS_TAB: 1", "Select graphics settings")
        action_confirmed(lambda: option(882, 185), r"SLT_PREFS_SAVED: .*quality=3", "Advance graphics preset to High")
        option(482, 108); option(684, 185)
        option(850, 108); option(882, 263); option(882, 341)
        option(666, 108); option(882, 263)
        option(852, 45)
        self.shell("am", "force-stop", PACKAGE)
        self.adb("logcat", "-c")
        self.shell("am", "start", "-W", "-n", COMPONENT)
        self.wait_menu()
        log=self.adb("logcat","-d","-s","raylib:I","*:S").decode(errors="replace")
        assert re.search(r"SLT_PREFS_LOADED: mobile=1 master=0.80 left=1 size=1.05 deadzone=0.245 quality=3",log), "Preferences did not survive restart"
        action_confirmed(lambda: self.tap(184,276), r"SLT_SETTINGS: opened mobile=1", "Reopen settings after restart")
        action_confirmed(lambda: option(850,108), r"SLT_SETTINGS_TAB: 4", "Select restored touch settings")
        self.capture(prefix + "settings-restored-custom")
        action_confirmed(lambda: option(126,500), r"SLT_PREFS_SAVED: master=0\.85 left=0 size=1\.00 deadzone=0\.220 quality=2", "Restore defaults before next display profile")
        action_confirmed(lambda: option(852,45), r"SLT_SETTINGS: saved quality=", "Close restored defaults")

    def online_check(self):
        pid=self.assert_alive()
        # Keep the startup buffer-geometry evidence: wait_menu verifies it again
        # after returning from OnlineActivity in the same native process.
        self.tap(456,220,wait=2)
        deadline=time.monotonic()+60
        while time.monotonic()<deadline:
            log=self.adb("logcat","-d","-s","RDAOnline:I","*:S").decode(errors="replace")
            if "OFFICIAL_CLIENT_READY" in log:break
            time.sleep(1)
        else:raise AssertionError("Official online WebView did not finish loading")
        activity=self.shell("dumpsys","activity","activities")
        assert "OnlineActivity" in activity, "Online did not open inside the app"
        deadline=time.monotonic()+120
        while time.monotonic()<deadline:
            frame=self.logical(self.image()).resize((160,90))
            if sum(max(pixel)>25 for pixel in frame.getdata())/(160*90)>.2:break
            time.sleep(1)
        else:raise AssertionError("Official client remained in preload; no rendered game")
        self.capture("online-official-client")
        self.shell("input","keyevent","KEYCODE_BACK")
        self.wait_menu()
        assert self.assert_alive()==pid, "Online return replaced the native process"

    def run(self, apk: Path):
        verify_icons(apk,Path(__file__).resolve().parents[1]/"Platform/Android",self.output)
        with zipfile.ZipFile(apk) as package:
            raw_names = [entry.orig_filename for entry in package.infolist()]
            assert not any("\\" in name for name in raw_names), "APK contains paths Android cannot resolve"
            assert "assets/Content/RuaDeAco/Art/UI/rua-de-aco-logo.png" in raw_names, "Canonical APK logo missing"
            assert sum(name.startswith("assets/") and not name.endswith("/") for name in raw_names) == 338, "Canonical APK must contain all 338 original assets"
            assert package.testzip() is None, "APK CRC check failed"
        self.adb("wait-for-device", timeout=90)
        self.shell("wm", "density", "160")
        self.shell("settings", "put", "system", "accelerometer_rotation", "0")
        self.shell("settings", "put", "system", "user_rotation", "0")
        self.shell("settings", "put", "global", "policy_control", "immersive.full=" + PACKAGE)
        self.shell("settings", "put", "secure", "immersive_mode_confirmations", "confirmed")
        self.adb("install", "-r", str(apk.resolve()), timeout=120)
        self.adb("logcat", "-c")
        device = {"abi": self.shell("getprop", "ro.product.cpu.abi").strip(),
                  "api": self.shell("getprop", "ro.build.version.sdk").strip(),
                  "model": self.shell("getprop", "ro.product.model").strip(),
                  "physicalDevice": False, "gpu": "CI emulator SwiftShader"}
        assert device["abi"] == "x86_64", "QA artifact must run on the x86_64 emulator"
        portrait_checks = []
        display_checks = []
        current_display = None
        cases = [("16:9", fighter) for fighter in range(6)] + [("20:9-portrait-natural", fighter) for fighter in range(3)]
        for display, fighter in cases:
            name = FIGHTERS[fighter]
            capture_prefix = "" if display == "16:9" else "wide-"
            self.shell("am", "force-stop", PACKAGE)
            if display != current_display:
                # The second profile starts from a naturally portrait phone.
                # The Activity must rotate its physical surface to landscape.
                self.shell("wm", "size", "1280x720" if display == "16:9" else "720x1600")
                current_display = display
            self.shell("am", "start", "-W", "-n", COMPONENT)
            self.wait_menu()
            expected_ratio = 1280 / 720 if display == "16:9" else 1600 / 720
            assert abs(self.width / self.height - expected_ratio) < 0.02, f"Wrong physical surface for {display}: {self.width}x{self.height}"
            if fighter == 0:
                display_checks.append({"profile": display, "width": self.width, "height": self.height})
            self.capture(f"{capture_prefix}{fighter:02}-{name}-00-title")
            if fighter == 0:
                self.settings_check(capture_prefix)
                if display == "16:9":self.online_check()
            self.tap(184, 220)  # Training; stationary opponent for this UI smoke.
            selection = self.capture(f"{capture_prefix}{fighter:02}-{name}-01-selection")
            for index in range(6):
                crop = selection.crop((33 + 98 * index, 54, 108 + 98 * index, 125))
                assert max(ImageStat.Stat(crop).stddev) > 12, f"Missing/blank portrait {index}"
            self.tap(71 + 98 * fighter, 105)
            self.capture(f"{capture_prefix}{fighter:02}-{name}-02-p1-chosen")
            self.tap(71 + 98 * ((fighter + 1) % 6), 105)
            self.capture(f"{capture_prefix}{fighter:02}-{name}-03-opponent-chosen")
            self.tap(121 + 198 * (fighter % 3), 300, wait=4)
            before = self.capture(f"{capture_prefix}{fighter:02}-{name}-04-match")
            self.assert_match(before)
            match_log = self.adb("logcat", "-d", "-s", "raylib:I", "*:S").decode(errors="replace")
            observed = re.findall(r"RDA_MATCH_STAGE: (\d+) p1=(\d+) p2=(\d+)", match_log)
            expected = (fighter % 3, fighter, (fighter + 1) % 6)
            assert observed and tuple(map(int, observed[-1])) == expected, f"Stage/fighter selection mismatch: expected={expected}, observed={observed[-1:]}"
            portrait_checks.append({"profile": display, "p1": name, "sixPortraitsRendered": True,
                                    "actualStage": expected[0], "actualFighters": list(expected[1:])})
            self.hold(106, 294, 650)
            self.hold(72, 260, 160)
            self.tap(536, 294)
            self.tap(572, 268)
            self.tap(604, 294)
            after = self.capture(f"{capture_prefix}{fighter:02}-{name}-05-after-input")
            self.assert_match(after)
            changed = sum(max(pixel) > 12 for pixel in ImageChops.difference(before, after).crop((0, 60, 640, 280)).getdata())
            assert changed > 100, "Gameplay frame did not update after injected input"
            self.tap(614, 20)
            paused = self.capture(f"{capture_prefix}{fighter:02}-{name}-06-paused")
            self.assert_pause(paused, True)
            self.tap(320, 130)
            resumed = self.capture(f"{capture_prefix}{fighter:02}-{name}-07-resumed")
            self.assert_match(resumed)
            self.assert_pause(resumed, False)
            pid = self.assert_alive()
            self.shell("input", "keyevent", "KEYCODE_HOME")
            time.sleep(1)
            self.shell("am", "start", "-W", "-n", COMPONENT)
            time.sleep(3)
            assert self.assert_alive() == pid, "Process restarted during short background/resume"
            lifecycle = self.capture(f"{capture_prefix}{fighter:02}-{name}-08-background-resume")
            self.assert_match(lifecycle)
            self.assert_pause(lifecycle, True)
            (self.output / f"{capture_prefix}{fighter:02}-{name}-logcat.txt").write_bytes(self.adb("logcat", "-d", "-v", "threadtime"))
            print(f"Android emulator UI smoke: {display}, {name}, actual arena {expected[0]}, input/pause/resume captured", flush=True)
        return {"device": device, "displayProfiles": display_checks, "fighters": portrait_checks,
                "arenasVisited": len({entry["actualStage"] for entry in portrait_checks}),
                "inputsInjected": ["right", "jump", "light", "heavy", "special"],
                "pauseAndResumeObserved": True, "backgroundRetainedMatch": True,
                "limits": ["No physical ARM64 devices", "No audio-output measurement", "No multitouch assertion",
                           "No gameplay parity or performance/latency conclusion from pixel smoke"]}

    def diagnostics(self):
        for filename, args in [("logcat.txt", ("logcat", "-d", "-v", "threadtime")),
                               ("crash-buffer.txt", ("logcat", "-b", "crash", "-d")),
                               ("activity.txt", ("shell", "dumpsys", "activity", "activities")),
                               ("window.txt", ("shell", "dumpsys", "window")),
                               ("memory.txt", ("shell", "dumpsys", "meminfo", PACKAGE))]:
            try:
                (self.output / filename).write_bytes(self.adb(*args, check=False, timeout=20))
            except Exception as error:
                (self.output / filename).write_text(str(error), encoding="utf-8")
        (self.output / "input-trace.json").write_text(json.dumps(self.trace, indent=2), encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apk", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--serial")
    args = parser.parse_args()
    qa = AndroidQA(args.output, args.serial)
    result = {"passed": False}
    try:
        result.update(qa.run(args.apk))
        result["passed"] = True
    except Exception as error:
        result["error"] = str(error)
        (args.output / "failure.txt").write_text(traceback.format_exc(), encoding="utf-8")
        try:
            qa.capture("failure-screen")
        except Exception:
            pass
    finally:
        qa.diagnostics()
        crash = (args.output / "crash-buffer.txt").read_text(encoding="utf-8", errors="replace")
        if PACKAGE in crash and re.search(r"Fatal signal|FATAL EXCEPTION|Abort message:", crash):
            result.update(passed=False, crashBufferFailure=True)
        logs = "\n".join(path.read_text(encoding="utf-8", errors="replace") for path in args.output.glob("*logcat.txt"))
        if re.search(r"RDA_ASSET_MISSING|RDA_STAGE_ASSET_MISSING|Missing canonical animation|Canonical stage assets incomplete", logs):
            result.update(passed=False, missingAssetFailure=True)
        result["captures"] = qa.captures
        (args.output / "result.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(json.dumps({key: value for key, value in result.items() if key != "captures"}, indent=2), flush=True)
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
