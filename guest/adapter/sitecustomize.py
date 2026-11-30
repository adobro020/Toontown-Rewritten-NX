# SPDX-License-Identifier: GPL-2.0-only
"""TTR NX2 (unofficial): run at every start of the guest's interpreter
(site.py imports it). Installs the runtime policy of ``nx2_runtime``; see
that module. rootfs/build.sh copies this file into the image's site-packages
and puts /opt/ttr-nx2/adapter on the path with a .pth file."""

try:
    import nx2_runtime
except ImportError:   # an image without the adapter: stay stock
    pass
else:
    nx2_runtime.install()
