# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): which build this adapter is.

"debug" in the source tree and in the test images; tools/stage_adapter.py
writes "release" into a release image's copy and leaves nx2_testhooks.py
out of it, so a release build cannot be pointed at a test server, whatever
flag it is given (docs/protocol.md, "Test redirection").
"""

BUILD = "debug"
