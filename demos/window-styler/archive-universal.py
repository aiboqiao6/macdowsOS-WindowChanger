"""Verify a package-universal.ps1 output against Release, then archive it."""

import argparse
import configparser
import hashlib
import json
import re
import zipfile
from pathlib import Path

from research.sdk_headers import verify_headers
from research.package_levels import verify_levels


SOURCE = Path(__file__).resolve().parent
MANIFEST = "runtime-manifest.json"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def require(condition, detail):
    if not condition:
        raise SystemExit(f"Package verification failed: {detail}")


def verify(root, x64, win32):
    raw = (root / MANIFEST).read_bytes()
    manifest = json.loads(raw.decode("utf-8-sig"))
    entries = {entry["path"]: entry for entry in manifest["files"]}
    require(manifest["algorithm"] == "SHA256" and len(entries) == len(manifest["files"]), MANIFEST)
    paths = {file.relative_to(root).as_posix(): file for file in root.rglob("*") if file.is_file()}
    require(set(entries) == set(paths) - {MANIFEST}, "missing or extra package files")
    for name, entry in entries.items():
        data = paths[name].read_bytes()
        require(len(data) == entry["bytes"] and digest(data) == entry["sha256"], name)
    guide = (SOURCE / "universal-runtime.md").read_text(encoding="utf-8-sig").split("## 构建和测试")[0]
    require(paths["README.md"].read_text(encoding="utf-8-sig").strip() == guide.strip(), "runtime guide")

    groups = json.loads((SOURCE / "package-host-sources.json").read_text(encoding="utf-8"))
    integrations = {}
    for folder, sources in groups.items():
        require(folder in (".", "windows-ribbon", "duilib-title"), folder)
        for source in sources:
            path = (SOURCE / source).resolve()
            target = (Path("host") / folder / path.name).as_posix()
            require(path.is_relative_to(SOURCE) and path.is_file() and target not in integrations, source)
            integrations[target] = path
    integrations["host/QtHost.exe"] = x64 / "qt-starter/QtHost.exe"
    for bits, build in ((64, x64), (32, win32)):
        for ext in ("dll", "lib"):
            name = f"WindowCaptionHost{bits}.{ext}"
            integrations[f"host/{name}"] = build / "Release" / name
    config = configparser.ConfigParser(interpolation=None)
    config.read(x64 / "Release/adapters.ini", encoding="utf-8-sig")
    widgets = config["Adapter256"] if "Adapter256" in config else {}
    if widgets.get("QtVersion") == "6.11.1":
        integrations["host/qt-6.11.1/generic/WindowChangerMdi.dll"] = x64 / "Release/WindowChangerMdi.dll"
        if widgets.get("QtMinGWFile"):
            integrations["host/qt-6.11.1-mingw/generic/WindowChangerMdi.dll"] = (
                x64 / "qt-host/mingw-6.11.1/Release/WindowChangerMdi.dll")
    versions = set(widgets.get("QtMsvcVersions", "").split(",")) & {"6.4.1", "6.8.3", "6.10.3"}
    if config.get("Adapter284", "QtVersion", fallback=None) == "5.15.2":
        versions.add("5.15.2")
    for version in sorted(versions):
        integrations[f"host/qt-{version}/generic/WindowChangerMdi.dll"] = (
            x64 / f"qt-host/msvc-{version}/Release/WindowChangerMdi.dll")
    if "host/SwingTitle.jar" in paths:
        integrations["host/SwingTitle.jar"] = SOURCE / "out/swing-kit/SwingTitle.jar"
        with zipfile.ZipFile(paths["host/SwingTitle.jar"]) as agent:
            classes = [n for n in agent.namelist() if n.endswith(".class")]
            require("org/macdows/title/SwingTitle.class" in classes and
                    "org/macdows/title/MetalRootTitle.class" in classes, "Swing title classes")
            # JAR manifest fields can span continuation lines. The optional
            # native companion must be the build named by this exact agent.
            main = agent.read("META-INF/MANIFEST.MF").decode("utf-8").replace("\r\n", "\n").split("\n\n", 1)[0]
            press = [line.split(":", 1)[1].strip().lower() for line in main.replace("\n ", "").splitlines()
                     if line.lower().startswith("window-press-sha256:")]
            native = "host/SwingWindowPress64.dll"
            require(bool(press) == (native in paths), "Swing press agent and native library must be paired")
            if press:
                require("org/macdows/title/WindowPress.class" in classes and
                        press == [digest(paths[native].read_bytes())], "Swing press library digest")
                integrations[native] = SOURCE / "out/swing-kit/window-press-x64/Release/SwingWindowPress64.dll"
            for name in classes:
                require(name.startswith("org/macdows/title/") and
                        agent.read(name)[:8] == bytes.fromhex("cafebabe00000034"),
                        f"Swing Java 8 class format: {name}")
    require(sorted(manifest["hostIntegrations"]) == sorted(integrations), "host integration list")
    require(sorted(n for n in paths if n.startswith("host/")) == sorted(integrations), "host files")
    verify_headers(root / "host")
    for name, source in integrations.items():
        require(name in paths and paths[name].read_bytes() == source.read_bytes(), name)

    runtime, programs, registered = [], ["host/QtHost.exe"], []
    for prefix, build in [("", x64), ("x86/", win32)]:
        dlls = (build / "runtime-Release.txt").read_text(encoding="utf-8-sig").splitlines()
        apps = ["WindowStyler.exe", "WindowInjector.exe", "WindowStyleHost.exe"]
        if not prefix:
            apps.append("WindowChangerUI.exe")
        for name in dlls + apps + ["adapters.ini"]:
            key = prefix + name
            require(key in paths and paths[key].read_bytes() == (build / "Release" / name).read_bytes(), key)
        runtime.extend(prefix + name for name in dlls)
        programs.extend(prefix + name for name in apps)
        registry = paths[prefix + "adapters.ini"].read_text(encoding="utf-8-sig")
        hooks = re.findall(r"(?m)^StyleHook=(.*)$", registry)
        if hooks:
            require(hooks == [dlls[0]] and prefix + hooks[0] in manifest["hooks"], prefix + "StyleHook")
        registered.extend(prefix + name for name in re.findall(r"^(?:File|QtMinGWFile)=(.+)$", registry, re.MULTILINE))
        for block in re.split(r"(?m)^\[Adapter\d+\]$", registry):
            versions = re.search(r"(?m)^QtMsvcVersions=(.+)$", block)
            if versions:
                primary = re.search(r"(?m)^File=(MacdowsQt(?:Quick)?Inline64-[0-9a-f]{12}\.dll)$", block)
                require(primary and not prefix, "unexpected additional Qt kit")
                for version in versions[1].split(","):
                    require(re.fullmatch(r"6\.[0-9]+\.[0-9]+", version), "invalid Qt version")
                    registered.append(primary[1].replace("Inline64-", f"Inline64-{version}-"))
    require(sorted(registered) == sorted(manifest["originalTitleAdapters"]), "registered adapters")
    runtime_files = [n for n in entries if Path(n).match("Macdows*.dll") or
                     Path(n).match("MacdowsAvaloniaBridge-*.runtimeconfig.json") or
                     Path(n).match("MacdowsDesktop-*.runtimeconfig.json")]
    require(sorted(runtime) == sorted(runtime_files), "runtime modules and configuration")
    require(sorted(programs) == sorted(n for n in entries if n.lower().endswith(".exe")), "executables")
    report = dict(package=root.name, files=len(entries), runtimeDlls=sum(n.endswith(".dll") for n in runtime), executables=len(programs),
                  registered=registered, hostIntegrations=sorted(integrations), manifestMatched=True, buildMatched=True)
    report['executionLevels'] = verify_levels(paths, programs)
    hashes = {name: entry["sha256"] for name, entry in entries.items()}
    hashes[MANIFEST] = digest(raw)
    return paths, hashes, report


def archive(output, paths, hashes):
    with zipfile.ZipFile(output, "x", zipfile.ZIP_DEFLATED) as bundle:
        for name in sorted(paths):
            bundle.write(paths[name], name)
    with zipfile.ZipFile(output) as bundle:
        require(sorted(bundle.namelist()) == sorted(hashes), output)
        for name, expected in hashes.items():
            require(digest(bundle.read(name)) == expected, f"{output.name}/{name}")
    return dict(archive=output.name, zipBytes=output.stat().st_size, zipSha256=digest(output.read_bytes()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--x64", type=Path, required=True)
    parser.add_argument("--win32", type=Path, required=True)
    parser.add_argument("--first-show", action="store_true", help="also archive the isolated Qt startup check")
    args = parser.parse_args()
    root = args.package.resolve()
    release = root.with_name(root.name + ".zip")
    kit = root.with_name(root.name + "-first-show.zip")
    checks = root.with_name(root.name + "-checks.json")
    for path in [release, checks] + ([kit] if args.first_show else []):
        require(not path.exists(), f"output already exists: {path}")
    paths, hashes, report = verify(root, args.x64, args.win32)
    if args.first_show:
        require(any(n.startswith("MacdowsQtInline64-") for n in report["registered"]), "Qt adapter missing")
        helpers = {name: args.x64 / "Release" / name for name in (
            "ControllerQtTests.exe", "ControllerQtTestHost.exe", "QtInlineTargets.exe", "IsolatedDesktopRunner.exe")}
        helpers["verify-first-show.cmd"] = SOURCE / "tests/controller/verify-first-show.cmd"
        helper_hashes = {name: digest(file.read_bytes()) for name, file in helpers.items()}
    report.update(archive(release, paths, hashes))
    if args.first_show:
        report["independentCheck"] = archive(kit, paths | helpers, hashes | helper_hashes)
        report["independentCheck"]["helpers"] = helper_hashes
    with checks.open("x", encoding="utf-8") as file:
        json.dump(report, file, indent=2)
        file.write("\n")
    print(checks)


if __name__ == "__main__":
    main()
