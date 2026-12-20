"""Build the firmware's compiler in a private directory, with C++ enabled."""

import os
import sys
from pathlib import Path

project = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(os.getenv("Q2_POD", project.parent / "q2-pod")) / "tools"))
os.environ["Q2_THIRDPARTY_CACHE"] = str(project / "build/cross")
os.environ.setdefault("Q2_THIRDPARTY_JOBS", "12")
import thirdparty

thirdparty.CTNG_CONFIG = thirdparty.CTNG_CONFIG.replace(
    "# CT_CC_LANG_CXX is not set", "CT_CC_LANG_CXX=y"
)
print(thirdparty.toolchain())
