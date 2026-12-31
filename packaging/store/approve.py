#!/usr/bin/env python3
"""A person's approval of a plugin for the store: records what the reviewed package touches in approved.json.

    approve.py <plugin id> <package.tar.gz> [your name]

Run review-plugin.py first and read its report. The approval holds for later versions of the plugin as long as what its native
code touches stays the same; if it changes, the review blocks until it is approved again.
"""
import json, os, sys, importlib.util
here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("review", os.path.join(here, "review-plugin.py"))
review = importlib.util.module_from_spec(spec); spec.loader.exec_module(review)
pid, pkg = sys.argv[1], sys.argv[2]
who = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("USER", "")
rep, _ = review.review(pkg, os.path.join(here, "plugins.json"), None)
if rep["blocking"]:
    print(review.render(rep)); sys.exit("blocked: not approved")
path = os.path.join(here, "approved.json")
data = json.load(open(path))
data[pid] = {"approved_by": who, "touches": sorted(k for k in rep["touches"] if not k.startswith("text:"))}
json.dump(data, open(path, "w"), indent=2, sort_keys=True); open(path, "a").write("\n")
print(f"approved {pid}: touches {data[pid]['touches']}")
