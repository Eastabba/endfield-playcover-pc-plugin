#!/usr/bin/env python3
"""Verify the source-only requirements for the open-source audit."""

from __future__ import annotations

import ast
import re
import subprocess
import sys
from pathlib import Path


CODE_SUFFIXES = {
    ".mm",
    ".hpp",
    ".h",
    ".cpp",
    ".c",
    ".S",
    ".sh",
    ".py",
    ".swift",
    ".lua",
    ".js",
}
PERSONAL_USER_PATH = re.compile(rb"/Users/(?!USER\b|example\b|yourname\b|\*|\.\.\.)[A-Za-z0-9._-]+/")
PERSONAL_CJK_VOLUME = re.compile(rb"/Volumes/[^\x00-\x7f]+")
CJK = re.compile(r"[\u2e80-\u2fff\u3000-\u303f\u3040-\u30ff\u3400-\u4dbf\u4e00-\u9fff\uf900-\ufaff\uff66-\uff9f]")


def tracked_files(root: Path) -> list[Path]:
    output = subprocess.check_output(["git", "-C", str(root), "ls-files", "-z"])
    return [root / name for name in output.decode().split("\0") if name]


def c_style_comments(path: Path, source: str) -> list[tuple[int, str]]:
    """Return C-style, shell-style, and Lua-style comment text with line numbers."""
    comments: list[tuple[int, str]] = []
    line = 1
    index = 0
    state = "normal"
    quote = ""
    raw_end = ""
    comment_line = 1
    comment = []
    suffix = path.suffix
    hash_comments = suffix in {".py", ".sh"}
    lua_comments = suffix == ".lua"

    def finish(end_line: int) -> None:
        if CJK.search("".join(comment)):
            comments.append((comment_line, "".join(comment)))
        comment.clear()

    while index < len(source):
        current = source[index]
        following = source[index + 1] if index + 1 < len(source) else ""

        if state == "normal":
            if current in "uULR":
                raw = re.match(r"(?:u8|u|U|L)?R\"([^()\\ ]*)\(", source[index:])
                if raw:
                    state = "raw-string"
                    raw_end = ")" + raw.group(1) + '"'
                    index += raw.end()
                    continue
            if current == "/" and following == "/":
                state = "line-comment"
                comment_line = line
                index += 2
                continue
            if current == "/" and following == "*":
                state = "block-comment"
                comment_line = line
                index += 2
                continue
            if lua_comments and current == "-" and following == "-":
                if source[index + 2 : index + 4] == "[[":
                    state = "block-comment"
                    comment_line = line
                    index += 4
                else:
                    state = "line-comment"
                    comment_line = line
                    index += 2
                continue
            if hash_comments and current == "#":
                state = "line-comment"
                comment_line = line
                index += 1
                continue
            if current in "'\"`":
                state = "string"
                if source[index : index + 3] == current * 3:
                    quote = current * 3
                    index += 3
                else:
                    quote = current
                    index += 1
                continue
            if current == "\n":
                line += 1
            index += 1
            continue

        if state == "line-comment":
            if current == "\n":
                finish(line)
                state = "normal"
                line += 1
            else:
                comment.append(current)
            index += 1
            continue

        if state == "block-comment":
            close = (current == "*" and following == "/") or (
                lua_comments and current == "]" and following == "]"
            )
            if close:
                finish(line)
                state = "normal"
                index += 2
                continue
            if current == "\n":
                line += 1
            comment.append(current)
            index += 1
            continue

        if state == "raw-string":
            if source.startswith(raw_end, index):
                state = "normal"
                index += len(raw_end)
            else:
                if current == "\n":
                    line += 1
                index += 1
            continue

        if current == "\\":
            index += 2
            continue
        if quote.endswith(quote[0] * 3):
            if source.startswith(quote, index):
                state = "normal"
                index += 3
                continue
        elif current == quote:
            state = "normal"
        if current == "\n":
            line += 1
        index += 1

    if state in {"line-comment", "block-comment"}:
        finish(line)
    return comments


def python_docstrings(path: Path, source: str) -> list[tuple[int, str]]:
    if path.suffix != ".py":
        return []
    tree = ast.parse(source, filename=str(path))
    strings: list[tuple[int, str]] = []

    def visit_body(body: list[ast.stmt]) -> None:
        if body and isinstance(body[0], ast.Expr):
            value = body[0].value
            if isinstance(value, ast.Constant) and isinstance(value.value, str):
                strings.append((body[0].lineno, value.value))
        for node in body:
            if isinstance(node, (ast.ClassDef, ast.FunctionDef, ast.AsyncFunctionDef)):
                visit_body(node.body)

    visit_body(tree.body)
    return [(line, value) for line, value in strings if CJK.search(value)]


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    files = tracked_files(root)
    failures: list[str] = []
    for path in files:
        relative = path.relative_to(root)
        if path.suffix in CODE_SUFFIXES:
            text = path.read_text(encoding="utf-8", errors="replace")
            raw = text.encode("utf-8", errors="ignore")
            for label, pat in (("personal /Users path", PERSONAL_USER_PATH), ("personal /Volumes path", PERSONAL_CJK_VOLUME)):
                m = pat.search(raw)
                if m:
                    failures.append(f"{label} {m.group(0).decode('utf-8', errors='replace')!r}: {relative}")
            for line, comment in c_style_comments(path, text):
                failures.append(f"CJK in comment at {relative}:{line}: {comment.strip()}")
            for line, docstring in python_docstrings(path, text):
                failures.append(f"CJK in docstring at {relative}:{line}: {docstring.strip()}")
        else:
            overlap = 128
            previous = b""
            with path.open("rb") as stream:
                while chunk := stream.read(1024 * 1024):
                    data = previous + chunk
                    for label, pat in (("personal /Users path", PERSONAL_USER_PATH), ("personal /Volumes path", PERSONAL_CJK_VOLUME)):
                        m = pat.search(data)
                        if m:
                            failures.append(f"{label} {m.group(0).decode('utf-8', errors='replace')!r}: {relative}")
                    previous = data[-overlap:]

    if failures:
        print("Open-source audit verification failed:", file=sys.stderr)
        print("\n".join(failures), file=sys.stderr)
        return 1
    print(f"Open-source audit verification passed for {len(files)} tracked files.")
    print("No CJK characters occur in code comments/docstrings.")
    print("No personal home or backup-volume path occurrences remain.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
