#!/usr/bin/env python3
"""
Policy check: no two headers the firmware can include may have names that
differ only in case. macOS and Windows disks ignore case by default, so
#include "afp.h" can find AFP.h there.
"""
import argparse
import re
import sys
from pathlib import Path

HEADER_EXTENSIONS = {".h", ".hh", ".hpp"}

# Clashes that break nothing, because every file that includes one of these
# finds its own in its own directory or names the directory. Rename new headers
# instead of adding them here.
KNOWN_CLASHES = [
  {"AFP.h", "afp.h"},
  {"Aes.h", "aes.h"},
  {"CPM.h", "cpm.h"},
  {"Console.h", "console.h"},
  {"Parser.h", "parser.h"},
  # One of each pair is in a directory that isn't on the include path
  {"Compiler.h", "compiler.h"},
  {"Delta.h", "delta.h"},
  {"SFTP.h", "sftp.h"},
  {"Threads.h", "threads.h"},
]

def build_argparser():
  parser = argparse.ArgumentParser(formatter_class=argparse.ArgumentDefaultsHelpFormatter)
  parser.add_argument("root", type=Path, help="top directory of the source tree")
  return parser

def project_dirs(root):
  """The directories in the INCLUDES list of src/CMakeLists.txt."""
  text = (root / "src/CMakeLists.txt").read_text(encoding="utf-8")
  includes = re.search(r"set\(INCLUDES\s(.*?)\)", text, re.DOTALL)
  if not includes:
    return []
  return [root / name for name in re.findall(r"\$\{CMAKE_SOURCE_DIR\}/(\S+)", includes[1])]

def component_dirs(root):
  """Every directory, as each component sets its own include path in its own way."""
  return [path for path in (root / "components").rglob("*") if path.is_dir()]

def find_headers(directories):
  """Maps each lowercase header name to the headers that have it in any case."""
  headers = {}
  for directory in directories:
    if not directory.is_dir():
      continue
    for path in directory.iterdir():
      if path.suffix.lower() in HEADER_EXTENSIONS:
        headers.setdefault(path.name.lower(), set()).add(path)
  return headers

def main():
  args = build_argparser().parse_args()
  project = project_dirs(args.root)
  components = component_dirs(args.root)
  if not project or not components:
    print(f"ERROR: No include directories found in {args.root}", file=sys.stderr)
    return 2

  found = False
  for paths in find_headers(project + components).values():
    names = {path.name for path in paths}
    if len(names) == 1 or names in KNOWN_CLASHES:
      continue
    found = True
    print("These header names differ only in case:", file=sys.stderr)
    for path in sorted(paths):
      print(f"    {path.relative_to(args.root)}", file=sys.stderr)
  return 1 if found else 0

if __name__ == "__main__":
  sys.exit(main())
