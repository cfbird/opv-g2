# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Where the sister projects are: cloned next to this one, or named in the environment (GSE, OPV, OPV_FPGA)."""
import os, sys
NEXT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
def find(name, place, what):
    p = os.environ.get(name) or os.path.join(NEXT, place)
    if not os.path.exists(p): sys.exit(f"{os.path.normpath(p)} is missing: {what}, or set {name}")
    return os.path.abspath(p)
def gse(): sys.path.insert(0, find("GSE", "dvbs2-fpga/gse", "clone github.com/cfbird/dvbs2-fpga next to this project"))          # speech.py, voices.py
def ori(name): return os.path.join(find("OPV", "opv-fpga/build/opv-cxx-demod/bin", "clone github.com/cfbird/opv-fpga next to this project and run its get-ori.sh"), name)
def model(): return find("OPV_FPGA", "opv-fpga/build/rx_fix", "clone github.com/cfbird/opv-fpga next to this project and build its model, see its README")
