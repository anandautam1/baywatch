"""Check docs/model/baywatch.sysml and render its diagrams to SVG.

Uses the official SysML v2 Pilot Implementation Jupyter kernel (Java) headless
through jupyter_client: the model is loaded as one cell (the kernel parses and
validates it against the SysML v2 libraries), then each view is drawn with
%viz, which returns SVG (PlantUML + Graphviz inside the kernel).

Usage:
    python render.py [--kernel-dir DIR] [--out DIR]

--kernel-dir holds the unpacked jupyter-sysml-kernel zip ("sysml/" inside it
has the jars and sysml.library); if it is empty, the pinned release is
downloaded there and its SHA-256 checked. Needs Java 21+ and Graphviz "dot".
Exits non-zero if the model has errors or a view does not render.
"""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
import hashlib
import urllib.request
import zipfile
from pathlib import Path

from jupyter_client.kernelspec import KernelSpecManager
from jupyter_client.manager import KernelManager

HERE = Path(__file__).resolve().parent
MODEL = HERE / "baywatch.sysml"
REPO = HERE.parent.parent

# SysML v2 Pilot Implementation, release 2026-10 (EPL-2.0). Bump all three together.
KERNEL_URL = ("https://github.com/Systems-Modeling/SysML-v2-Pilot-Implementation/"
              "releases/download/2026-10/jupyter-sysml-kernel-0.64.0.zip")
KERNEL_SHA256 = "f6d1a50d1446396c8a1c060d84a448fbb498f178ceea99d7e232a50354afa7ac"

# (file name, %viz arguments): one SVG per view, used by docs/system-model.md
VIEWS = [
    ("garage-setup", "--view=interconnection Baywatch::Garage::TypicalGarage --style=LR"),
    ("m5cam", "--view=interconnection Baywatch::Hardware::M5Cam --style=LR"),
    ("firmware", "--view=interconnection Baywatch::Software::Firmware"),
    ("motion-states", "--view=state Baywatch::Software::MotionDetector"),
    ("check-frame", "--view=action Baywatch::Software::CheckFrame"),
    ("requirements", "--view=tree Baywatch::Requirements"),
    ("desk-hub", "--view=interconnection Baywatch::Desk::HomeOffice --style=LR"),
    ("desk-firmware", "--view=interconnection Baywatch::Desk::DeskFirmware"),
    ("desk-move", "--view=state Baywatch::Desk::DeskMove"),
    ("door-control", "--view=interconnection Baywatch::PlannedDoorControl::GarageWithDoorControl --style=LR"),
]


def run(client, code: str, timeout: float = 300) -> tuple[list[str], list[str]]:
    """Execute code; return (text outputs, svg outputs). Raise on kernel errors."""
    msg_id = client.execute(code, store_history=False)
    texts: list[str] = []
    svgs: list[str] = []
    while True:
        msg = client.get_iopub_msg(timeout=timeout)
        if msg["parent_header"].get("msg_id") != msg_id:
            continue
        kind, content = msg["msg_type"], msg["content"]
        if kind == "stream":
            texts.append(content["text"])
        elif kind in ("display_data", "execute_result"):
            data = content.get("data", {})
            if "image/svg+xml" in data:
                svgs.append(data["image/svg+xml"])
            elif "text/plain" in data:
                texts.append(data["text/plain"])
        elif kind == "error":
            raise RuntimeError(f"{content['ename']}: {content['evalue']}")
        elif kind == "status" and content["execution_state"] == "idle":
            break
    while True:  # skip replies to other requests (e.g. kernel_info at startup)
        reply = client.get_shell_msg(timeout=timeout)
        if reply["parent_header"].get("msg_id") == msg_id:
            break
    if reply["content"].get("status") != "ok":
        raise RuntimeError(f"kernel reply: {reply['content']}")
    return texts, svgs


def fetch_kernel(kernel_dir: Path) -> None:
    """Download and unpack the pinned kernel unless it is already there."""
    if (kernel_dir / "sysml" / "sysml.library").is_dir():
        return
    kernel_dir.mkdir(parents=True, exist_ok=True)
    archive = kernel_dir / "kernel.zip"
    print(f"downloading {KERNEL_URL}")
    urllib.request.urlretrieve(KERNEL_URL, archive)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    if digest != KERNEL_SHA256:
        archive.unlink()
        sys.exit(f"kernel SHA-256 mismatch: {digest}")
    with zipfile.ZipFile(archive) as z:
        z.extractall(kernel_dir)
    archive.unlink()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kernel-dir", type=Path, default=REPO / "build-model" / "kernel")
    ap.add_argument("--out", type=Path, default=HERE / "svg")
    args = ap.parse_args()

    fetch_kernel(args.kernel_dir)
    sysml_dir = (args.kernel_dir / "sysml").resolve()
    jar_glob = str(sysml_dir / "*")
    library = sysml_dir / "sysml.library"
    dot = shutil.which("dot")
    if not library.is_dir():
        sys.exit(f"no sysml.library in {sysml_dir}")
    if dot is None:
        sys.exit("Graphviz 'dot' not found on PATH")

    with tempfile.TemporaryDirectory() as tmp:
        spec_dir = Path(tmp) / "kernels" / "sysml"
        spec_dir.mkdir(parents=True)
        (spec_dir / "kernel.json").write_text(json.dumps({
            "argv": ["java", "-cp", jar_glob, "org.omg.sysml.jupyter.kernel.ISysML",
                     "{connection_file}"],
            "display_name": "SysML",
            "language": "sysml",
            "env": {"ISYSML_LIBRARY_PATH": str(library), "ISYSML_GRAPHVIZ_PATH": dot},
        }))
        ksm = KernelSpecManager(kernel_dirs=[str(Path(tmp) / "kernels")])
        # Not start_new_kernel(): it passes extra kwargs to start_kernel(), so a
        # custom kernel_spec_manager would be ignored.
        km = KernelManager(kernel_name="sysml", kernel_spec_manager=ksm)
        km.start_kernel(stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        client = km.client()
        client.start_channels()
        client.wait_for_ready(timeout=180)
        try:
            texts, _ = run(client, MODEL.read_text())
            report = "".join(texts)
            print(report.strip())
            if "ERROR" in report:
                print("model has errors", file=sys.stderr)
                return 1

            args.out.mkdir(parents=True, exist_ok=True)
            for name, viz in VIEWS:
                texts, svgs = run(client, f"%viz {viz}")
                if not svgs:
                    print(f"{name}: no SVG ({''.join(texts).strip()})", file=sys.stderr)
                    return 1
                (args.out / f"{name}.svg").write_text(svgs[0])
                print(f"{name}.svg  ({viz})")
        finally:
            client.stop_channels()
            km.shutdown_kernel(now=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
