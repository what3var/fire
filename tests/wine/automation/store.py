# the store of the packages a script uses, with their libraries for Windows (python store.py <store> <libraries> <new store>): the forge of Windows has no compiler here
import glob, json, os, shutil, sys
store, libraries, out = sys.argv[1:]
for folder in glob.glob(store + "/*"):
    name = json.load(open(folder + "/package.json"))["name"] if os.path.exists(folder + "/package.json") else ""
    if name not in ("fire-io", "fire-filesystem", "fire-process", "fire-time", "fire-json", "fire-compression", "fire-hash", "fire-automation"): continue
    to = out + "/" + os.path.basename(folder)
    shutil.copytree(folder, to)
    package = json.load(open(to + "/package.json"))
    for i in package.get("imports", []):
        dll = "fire_pkg_%s_%s.dll" % (name.replace("-", "_"), i["name"])
        if "native" in i and os.path.exists(libraries + "/" + dll):
            shutil.copy(libraries + "/" + dll, to)
            i["native"]["libraries"] = {"win-x64": dll}
    json.dump(package, open(to + "/package.json", "w"))
