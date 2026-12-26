"""Prints every path of a mounted image with all its extended attributes, SELinux label included."""
import os
import sys

root = sys.argv[1]
for d, dirs, files in os.walk(root):
    links = [os.path.join(d, x) for x in dirs if os.path.islink(os.path.join(d, x))]
    for p in [d] + [os.path.join(d, f) for f in files] + links:
        for a in sorted(os.listxattr(p, follow_symlinks=False)):
            v = os.getxattr(p, a, follow_symlinks=False)
            print(os.path.relpath(p, root), a, v if a == 'security.selinux' else v.hex())
