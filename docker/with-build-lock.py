"""Serialize the build entry points that share the Docker work volume."""

import fcntl
import os
import sys

with open(".build.lock", "a") as lock:
    fcntl.flock(lock, fcntl.LOCK_EX)
    os.set_inheritable(lock.fileno(), True)
    os.environ["NUGGET_BUILD_LOCKED"] = "1"
    os.execvp(sys.argv[1], sys.argv[1:])
