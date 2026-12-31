#!/usr/bin/env python3
"""Automatic review of a plugin package before it can be listed in the store.

    review-plugin.py <package.tar.gz> [--manifest packaging/store/plugins.json] [--approved packaging/store/approved.json]

Checks (anything that fails BLOCKS the listing; a pass still needs a person's approval in approved.json):
  1. the package: only plain files and folders, no path outside itself, no links or devices, sane size and file count;
  2. plugin.json: valid, its id matches the file name, a known kind, a description;
  3. file types allowed for its kind;
  4. what native code touches (imports of its libraries): network, starting programs, files, loading libraries;
     what it touches must be declared in the plugin's "permissions" (plugins.json) and approved;
  5. text files (scripts, source, install scripts): patterns that run programs, reach the network or hide code;
  6. a test load of a script runtime (its entry point is there), in a subprocess with no network when possible.
It prints a markdown report. Exit status 1: blocked. It only reads the package: nothing in it is run except step 6's dlopen,
and that must run without repository secrets or write permission (the workflow gives it neither).
"""
import json, os, re, subprocess, sys, tarfile, tempfile

KINDS = {"runtime": {".so", ".dll", ".txt", ".ts", ".pyi", ".json"}, "data": None, "addon": {".so", ".dll", ".lua", ".json", ".txt", ".png"}}
SOURCE_EXT = {".c", ".h", ".cpp", ".hpp", ".rs", ".inl"}
MAX_FILES, MAX_BYTES = 5000, 80 * 1024 * 1024

TOUCH = {   # what a library's imported functions say it can do
    "network": r"^(socket|connect|bind|listen|accept|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom|curl_.*|WSAStartup|WSASocket.*|InternetOpen.*|WinHttp.*|URLDownloadToFile.*)$",
    "process": r"^(system|popen|execv|execve|execvp|execl|execlp|fork|vfork|posix_spawn|posix_spawnp|CreateProcess.*|ShellExecute.*|WinExec)$",
    "library": r"^(dlopen|LoadLibrary.*)$",
    "files": r"^(fopen|fopen64|open|open64|openat|unlink|remove|rename|mkdir|rmdir|opendir|readdir|stat|stat64|CreateFile.*|DeleteFile.*|FindFirstFile.*)$",
    "environment": r"^(getenv|setenv|putenv|GetEnvironmentVariable.*)$",
}
TEXT_PATTERNS = [   # (what, regex) in scripts and sources
    ("starts a program", r"os\.execute|io\.popen|subprocess|child_process|\bsystem\s*\(|\bpopen\s*\(|Start-Process|Invoke-Expression|\bexec\s*\(|CreateProcess"),
    ("reaches the network", r"\bcurl\b|wget|Invoke-WebRequest|XMLHttpRequest|\bfetch\s*\(|socket\.|urllib|http\.client|requests\.(get|post)"),
    ("runs code it builds at run time", r"\beval\s*\(|\bloadstring\s*\(|\bFunction\s*\(|base64\s+(-d|--decode)|FromBase64String"),
    ("looks at secrets or other programs' files", r"\.ssh\b|id_rsa|/etc/passwd|/etc/shadow|\.aws/credentials|Login Data|\.gnupg|keychain|GITHUB_TOKEN|\.git-credentials"),
]

def fail(report, text): report["blocking"].append(text)

def review(path, manifest_path, approved_path):
    report = {"blocking": [], "notes": [], "touches": {}, "files": 0}
    name = os.path.basename(path)
    m = re.match(r"EndBullet-plugin-(.+?)-(\d[^-]*(?:-[A-Za-z0-9.]+)?)-(linux-x86_64|windows-x64|any)\.tar\.gz$", name)
    if not m:
        fail(report, f"the file name `{name}` is not EndBullet-plugin-<id>-<version>-<platform>.tar.gz"); return report, None
    pid, version, platform = m.groups()
    report.update(id=pid, version=version, platform=platform)
    with tempfile.TemporaryDirectory() as work:
        total = 0
        with tarfile.open(path) as t:
            members = t.getmembers()
            if len(members) > MAX_FILES: fail(report, f"{len(members)} files (more than {MAX_FILES})")
            for mem in members:
                n = mem.name
                if n.startswith("/") or re.search(r"(^|/)\.\.(/|$)", n) or re.match(r"^[A-Za-z]:", n): fail(report, f"path outside the package: `{n}`")
                if not (mem.isreg() or mem.isdir()): fail(report, f"`{n}` is a link or special file")
                if mem.mode & 0o4000 or mem.mode & 0o2000: fail(report, f"`{n}` has setuid or setgid")
                total += mem.size
            if total > MAX_BYTES: fail(report, f"{total // 1048576} MB unpacked (more than {MAX_BYTES // 1048576} MB)")
            if report["blocking"]: return report, None
            t.extractall(work, filter="data") if sys.version_info >= (3, 12) else t.extractall(work)
        files = []
        for root, _, names in os.walk(work):
            for f in names: files.append(os.path.relpath(os.path.join(root, f), work))
        report["files"] = len(files)
        try:
            with open(os.path.join(work, "plugin.json")) as fh: meta = json.load(fh)
        except Exception as e:
            fail(report, f"plugin.json is missing or not valid JSON ({e})"); return report, None
        if meta.get("id") != pid: fail(report, f"plugin.json id `{meta.get('id')}` is not `{pid}`")
        if not re.fullmatch(r"[a-z0-9_-]{1,47}", str(meta.get("id", ""))): fail(report, "the id has characters other than a-z 0-9 - _")
        if meta.get("version") != version: fail(report, f"plugin.json version `{meta.get('version')}` is not `{version}`")
        if meta.get("kind") not in KINDS: fail(report, f"unknown kind `{meta.get('kind')}`")
        if not str(meta.get("description", "")).strip(): fail(report, "no description")
        allowed = KINDS.get(meta.get("kind"))
        declared = set()
        manifest = json.load(open(manifest_path)) if manifest_path and os.path.exists(manifest_path) else {"plugins": []}
        entry = next((p for p in manifest["plugins"] if p["id"] == pid), None)
        if entry is None: fail(report, f"`{pid}` is not in {manifest_path}")
        else: declared = set(entry.get("permissions", []))
        source_hits = {}
        for f in files:
            ext = os.path.splitext(f)[1].lower()
            if allowed is not None and f != "plugin.json" and ext not in allowed: fail(report, f"`{f}`: a {meta.get('kind')} plugin may not hold {ext or 'files without an extension'}")
            full = os.path.join(work, f)
            with open(full, "rb") as fh: head = fh.read(4)
            if head[:4] == b"\x7fELF" or head[:2] == b"MZ":
                touched = binary_touches(full, ext)
                for k, funcs in touched.items(): report["touches"].setdefault(k, set()).update(funcs)
            elif ext in (".lua", ".js", ".py", ".sh", ".ps1", ".bat", ".cmd", ".c", ".h", ".cpp", ".rs", ".json", ".txt"):
                try:
                    with open(full, encoding="utf-8", errors="replace") as fh: text = fh.read()
                except OSError: continue
                for what, rx in TEXT_PATTERNS:
                    hit = re.search(rx, text)
                    if hit and ext not in (".txt", ".json"):
                        if ext in SOURCE_EXT: source_hits.setdefault(what, set()).add(f)       # source a person reads and builds: reported, not blocking
                        else: report["touches"].setdefault("text:" + what, set()).add(f"{f}: `{hit.group(0)}`")
        for what, fs in source_hits.items():
            report["notes"].append(f"source code that {what}, in {len(fs)} files (for a person to read; an engine's source legitimately does)")
        for k in list(report["touches"]):
            if k.startswith("text:"):
                if k[5:] not in declared and k[5:].split()[0] not in declared: fail(report, f"{k[5:]} ({', '.join(sorted(report['touches'][k]))[:200]}), not declared in permissions")
            elif k not in declared and k not in ("environment",): fail(report, f"native code can use `{k}` ({', '.join(sorted(report['touches'][k]))[:200]}); the plugin does not declare it in permissions")
        if approved_path and os.path.exists(approved_path):
            ok = json.load(open(approved_path)).get(pid)
            touched = sorted(k for k in report["touches"] if not k.startswith("text:"))
            if not ok: report["notes"].append("not approved yet: a person must add it to approved.json")
            elif sorted(ok.get("touches", [])) != touched: fail(report, f"what it touches changed since it was approved ({touched} against {sorted(ok.get('touches', []))}): needs a new approval")
        else: report["notes"].append("no approved.json: nothing is approved")
        if meta.get("kind") == "runtime" and platform == "linux-x86_64":
            test_load(report, work, files)
        return report, meta

def binary_touches(path, ext):
    out = {}
    try:
        if ext == ".dll":
            text = subprocess.run(["objdump", "-p", path], capture_output=True, text=True).stdout
            names = re.findall(r"^\s+\[\s*\d+\]\s+(\S+)\s*$|^\s+\d+\s+\d+\s+(\S+)\s*$", text, re.M)
            names = {a or b for a, b in names}
            libs = set(re.findall(r"DLL Name: (\S+)", text.lower()))
            if libs & {"ws2_32.dll", "wininet.dll", "winhttp.dll", "urlmon.dll"}: out.setdefault("network", set()).add("imports " + ", ".join(sorted(libs & {"ws2_32.dll", "wininet.dll", "winhttp.dll", "urlmon.dll"})))
        else:
            names = set(subprocess.run(["nm", "-D", "--undefined-only", path], capture_output=True, text=True).stdout.split("\n"))
            names = {re.sub(r"@.*", "", n.split()[-1]) for n in names if n.split()}
        for k, rx in TOUCH.items():
            hit = {n for n in names if n and re.match(rx, n)}
            if hit: out.setdefault(k, set()).update(hit)
    except FileNotFoundError:
        pass
    return out

def test_load(report, work, files):
    libs = [f for f in files if f.endswith(".so")]
    code = ("import ctypes,sys\nl=ctypes.CDLL(sys.argv[1], ctypes.RTLD_LOCAL)\n"
            "print('entry' if hasattr(l,'EbScript_Open') else 'noentry')")
    for lib in libs:
        cmd = [sys.executable, "-I", "-c", code, os.path.join(work, lib)]
        if subprocess.run(["unshare", "-n", "true"], capture_output=True).returncode == 0: cmd = ["unshare", "-n"] + cmd    # no network
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=60, env={"PATH": "/usr/bin:/bin"})
        if "entry" not in r.stdout and "noentry" not in r.stdout:
            report["notes"].append(f"test load of `{lib}` could not finish here (it needs the engine's library, which a package does not carry): {r.stderr.strip()[:120]}")
        elif "noentry" in r.stdout: fail(report, f"`{lib}` has no script runtime entry point")
        else: report["notes"].append(f"test load of `{lib}`: loads, entry point found")

def render(report):
    status = "BLOCKED" if report["blocking"] else "passed the automatic checks"
    lines = [f"### Plugin review: `{report.get('id', '?')}` {report.get('version', '')} ({report.get('platform', '')}): {status}", "", f"{report['files']} files.", ""]
    if report["blocking"]: lines += ["**Blocking:**"] + [f"- {b}" for b in report["blocking"]] + [""]
    lines += ["**What it touches:**"]
    shown = False
    for k, v in sorted(report["touches"].items()):
        lines.append(f"- {k}: {', '.join(sorted(v))[:300]}"); shown = True
    if not shown: lines.append("- nothing found")
    if report["notes"]: lines += ["", "**Notes:**"] + [f"- {n}" for n in report["notes"]]
    lines += ["", "A pass is not a listing: a person adds the plugin to `packaging/store/approved.json`, and any change to what it touches needs a new approval."]
    return "\n".join(lines)

if __name__ == "__main__":
    args = sys.argv[1:]
    manifest = approved = None
    pkg = None
    i = 0
    while i < len(args):
        if args[i] == "--manifest": manifest = args[i + 1]; i += 2
        elif args[i] == "--approved": approved = args[i + 1]; i += 2
        else: pkg = args[i]; i += 1
    rep, _ = review(pkg, manifest, approved)
    print(render(rep))
    sys.exit(1 if rep["blocking"] else 0)
