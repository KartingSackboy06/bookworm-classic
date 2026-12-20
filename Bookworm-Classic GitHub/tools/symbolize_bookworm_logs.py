#!/usr/bin/env python3
"""Turns the memory addresses in Bookworm Vita log files into function names, for every build you still have.

Usage (Docker must be running, same as for building):
    python3 symbolize_bookworm_logs.py  <folder or log file> [<folder or log file> ...]

Give it the folders that hold your Bookworm-Translator-rNN build folders, plus the log .txt files (or their folder).
Each log is matched to a build by version number. It writes bookworm_symbols.txt in the current folder.
Nothing is changed in any build folder.
"""
import json, os, re, subprocess, sys

IMAGE = "vitasdk/vitasdk:latest"
OUT = "bookworm_symbols.txt"


def read_log(path):
    """version, report anchor address and every call-site address in one log (None if it is not a Bookworm debug log)."""
    try:
        with open(path, "r", errors="replace") as f:
            text = f.read()
    except OSError:
        return None
    ver = re.search(r"^Bookworm Vita v(\d+\.\d+\.\d+)", text, re.M)
    ref = re.search(r"^\[mem\] ref=0x([0-9a-fA-F]+)", text, re.M)
    if not ver or not ref:
        return None
    addrs = set(int(a, 16) & ~1 for a in re.findall(r"^\[(?:live|alloc)\] 0x([0-9a-fA-F]+) ", text, re.M))
    return {"path": path, "version": ver.group(1), "ref": int(ref.group(1), 16) & ~1, "addrs": sorted(addrs)}


def find_inputs(roots):
    logs, builds = [], []
    for root in roots:
        if os.path.isfile(root):
            info = read_log(root)
            if info:
                logs.append(info)
            else:
                print("not a Bookworm debug log, skipped:", root)
            continue
        for dirpath, dirnames, filenames in os.walk(root):
            dirnames[:] = [d for d in dirnames if d not in ("node_modules", ".git", "CMakeFiles", "out_all", "work_src")]
            if "BookwormVita" in filenames and dirpath.endswith(os.path.join("vita", "build")):
                top = os.path.dirname(os.path.dirname(dirpath))
                try:
                    with open(os.path.join(top, "platform", "bookworm_version.h"), errors="replace") as f:
                        m = re.search(r'BOOKWORM_VITA_VERSION\s+"([^"]+)"', f.read())
                except OSError:
                    m = None
                if m:
                    builds.append({"dir": os.path.abspath(dirpath), "version": m.group(1)})
            for name in filenames:
                if name.lower().endswith((".txt", ".log")):
                    p = os.path.join(dirpath, name)
                    if os.path.getsize(p) < 80 * 1024 * 1024:
                        info = read_log(p)
                        if info:
                            logs.append(info)
    return logs, builds


def docker(build_dir, script, stdin=""):
    r = subprocess.run(["docker", "run", "--rm", "-i", "-v", build_dir + ":/e:ro", IMAGE, "sh", "-c", script],
                       input=stdin, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(r.stderr.strip()[-600:] or "docker failed")
    return r.stdout


def inspect(build_dir):
    """address of zuma_mem_report and the return address of every call to operator new."""
    out = docker(build_dir,
                 "arm-vita-eabi-nm /e/BookwormVita | grep ' zuma_mem_report$'; echo ----; "
                 "arm-vita-eabi-objdump -d --no-show-raw-insn /e/BookwormVita | grep -E 'blx?(\\.w)?[[:space:]].*<_Zn[wa]j'")
    head, calls = out.split("----", 1)
    anchor = int(head.split()[0], 16) & ~1
    returns = set()
    for line in calls.splitlines():
        m = re.match(r"\s*([0-9a-f]+):", line)
        if m:
            returns.add(int(m.group(1), 16) + 4)
    return anchor, returns


def addr2line(build_dir, addrs):
    """{address: [[function, file:line], ...]} innermost first."""
    # one byte pair back = inside the call instruction, so the line is the call and not whatever follows it
    stdin = "".join("0x%x\n" % (a - 2) for a in addrs)
    out = docker(build_dir, "xargs arm-vita-eabi-addr2line -e /e/BookwormVita -a -f -C -i", stdin)
    result, cur, pending = {}, None, None
    for line in out.splitlines():
        if re.match(r"^0x[0-9a-f]+$", line):
            cur, pending = int(line, 16) + 2, None
            result[cur] = []
        elif cur is not None:
            if pending is None:
                pending = line
            else:
                result[cur].append([pending, re.sub(r"^/w/", "", line)])
                pending = None
    return result


def main():
    roots = sys.argv[1:]
    if not roots:
        print(__doc__)
        return 1
    logs, builds = find_inputs([os.path.expanduser(r) for r in roots])
    seen, unique = set(), []
    for l in logs:
        key = (l["version"], l["ref"], tuple(l["addrs"]))
        if key not in seen:
            seen.add(key)
            unique.append(l)
    logs = unique
    print("logs found:  ", ", ".join("%s (v%s)" % (os.path.basename(l["path"]), l["version"]) for l in logs) or "none")
    print("builds found:", ", ".join("v%s in %s" % (b["version"], b["dir"]) for b in builds) or "none")
    if not logs or not builds:
        print("Need at least one log and one build folder that still has vita/build/BookwormVita.")
        return 1

    report, cache = [], {}
    for log in logs:
        same = [b for b in builds if b["version"] == log["version"]]
        if not same:
            print("no build folder for v%s (%s)" % (log["version"], os.path.basename(log["path"])))
            report.append({"log": os.path.basename(log["path"]), "version": log["version"], "error": "no matching build folder"})
            continue
        best = None
        for b in same:
            print("checking v%s build in %s ..." % (b["version"], b["dir"]), flush=True)
            try:
                if b["dir"] not in cache:
                    cache[b["dir"]] = inspect(b["dir"])
            except (RuntimeError, ValueError, IndexError) as e:
                print("  could not read it:", e)
                continue
            anchor, returns = cache[b["dir"]]
            mapped = [a - log["ref"] + anchor for a in log["addrs"]]
            hits = sum(1 for a in mapped if a in returns)
            score = hits / max(1, len(mapped))
            print("  %d of %d addresses land right after a memory request (%.0f%%)" % (hits, len(mapped), 100 * score))
            if best is None or score > best[0]:
                best = (score, b, mapped)
        if best is None:
            report.append({"log": os.path.basename(log["path"]), "version": log["version"], "error": "build could not be read"})
            continue
        score, b, mapped = best
        names = addr2line(b["dir"], mapped)
        report.append({"log": os.path.basename(log["path"]), "version": log["version"], "match": round(score, 3),
                       "sites": {"0x%x" % a: names.get(m, []) for a, m in zip(log["addrs"], mapped)}})
        if score < 0.5:
            print("  warning: only %.0f%% of the addresses match - this build folder is probably not the one that wrote the log" % (100 * score))
        else:
            print("  match is good enough (some addresses are always missed: calls the compiler turned into jumps)")

    with open(OUT, "w") as f:
        json.dump(report, f, indent=0)
    print("\nwrote", os.path.abspath(OUT), "- please attach that file to the chat.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
