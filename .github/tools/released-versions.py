#!/usr/bin/env python3
"""Writes tests/released-versions.txt: the plug-in majors of the previous release.

For each plug-in identifier that a release shipped (the Arena bundle of a release build), the
highest major that the release registered. The ctest test regression_plugin_majors
(tests/common/plugin_majors.cmake) checks that no plug-in's major is more than 1 above it: a
saved project needs at most one new major per release cycle (an incompatible change), and an
unreleased major changes in place.

The sources are read at the release tag (git show), without building them:
- the sources of the bundle: the PLUGINOBJECTS of Bundle/Makefile (the releases built with
  make), with its conditional lines as the release builds had them (CONDITIONS below: Natron's
  tools/jenkins/build-plugins.sh passes only LICENSE, and the SDKs have sox, so AudioCurve is
  in and RichText is not); without Bundle/Makefile (the CMake releases), the sources of the
  Arena target of CMakeLists.txt, set(SOURCES ...), list(APPEND SOURCES ...) and the object
  libraries that it links, with the if() conditions as the release builds have them
  (CMAKE_CONDITIONS below);
- in them, each mRegisterPluginFactoryInstance(p) and the declaration of p,
  "Factory p(identifier, major, minor);" or, for a versioned factory
  (mDeclarePluginFactoryVersioned), "Factory<major> p(identifier, minor);", whose identifier
  and major are literals or macros (#define in the source or in the headers of the repository
  that it includes);
- registrations inside "#ifdef DEBUG" blocks (debug builds only) are left out.
It never guesses about the plug-ins: it stops with an error on a declaration it cannot
evaluate, a macro with two different definitions, PLUGINOBJECTS or Arena sources under a
Makefile or CMake condition that it doesn't know, or a registration under "#if 0", in the
#else of "#ifndef DEBUG", or under a condition on DEBUG other than "#ifdef DEBUG",
"#if defined(DEBUG)" and their negations (and the #else of "#ifdef DEBUG"). Any other #if
condition is taken as compiled.

After each release, regenerate it and commit the result (the release tag must be fetched):

    .github/tools/released-versions.py > tests/released-versions.txt

Usage: released-versions.py [TAG]
  TAG: the release tag (default: the newest Natron-X.Y.Z tag that is an ancestor of HEAD;
       release candidates and betas, Natron-X.Y.Z-*, are not releases).
"""

import os
import re
import subprocess
import sys

# The conditions of Bundle/Makefile (without spaces), and whether the release builds had them on
CONDITIONS = {
    "ifeq($(shellpkg-config--existssox&&echoyes),yes)": True,  # sets AUDIO: the SDKs have sox
    "ifeq($(AUDIO),ON)": True,
    "ifeq($(RICHTEXT),ON)": False,  # not passed by build-plugins.sh
    "ifneq($(LICENSE),COMMERCIAL)": True,  # the releases are GPL
    "ifneq($(LEGACYIM),1)": True,
}
# The if() conditions of CMakeLists.txt (spaces collapsed), as the release builds have them
CMAKE_CONDITIONS = {
    "BUILD_AUDIO": True,  # the SDKs have sox
    "RICHTEXT": False,  # not shipped
    'OFX_LICENSE STREQUAL "GPL"': True,  # the releases are GPL
    "NOT LEGACYIM": True,
}
TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def git(*args):
    """Returns the output of git in the repository.

    Raises:
        subprocess.CalledProcessError: git fails.
    """
    return subprocess.run(("git", "-C", TOP) + args, check=True, capture_output=True,
                          text=True, errors="replace").stdout


def version(tag):
    """Returns the version tuple of a Natron-X.Y.Z tag, for sorting."""
    return tuple(int(x) for x in tag[len("Natron-"):].split("."))


def default_tag():
    """Returns the newest Natron-X.Y.Z tag that is an ancestor of HEAD (not RCs or betas)."""
    tags = [t for t in git("tag", "--merged", "HEAD", "--list", "Natron-*").split()
            if re.fullmatch(r"Natron-\d+\.\d+\.\d+", t)]
    if not tags:
        sys.exit("released-versions.py: no Natron-X.Y.Z tag is an ancestor of HEAD"
                 " (git fetch --tags)")
    return max(tags, key=version)


def strip_comments(text):
    """Returns the C++ text without its comments (each one replaced by its newlines).

    String and character literals are kept as they are: a "//", "/*" or quote inside one
    starts no comment or string. A quote after a letter, a digit or "_" (a digit separator:
    1'000) starts no character literal, except after a u8, u, U or L prefix.
    """
    return re.sub(r"(?<!\w)(?:u8|[uUL])?'(?:\\.|[^'\\\n])+'|\"(?:\\.|[^\"\\])*\""
                  r"|//[^\n]*|/\*.*?\*/",
                  lambda m: m.group(0) if m.group(0)[0] != "/" else
                  "\n" * m.group(0).count("\n"), text, flags=re.S)


def makefile_sources(tag, files):
    """Returns the .cpp files of the PLUGINOBJECTS of Bundle/Makefile that the release built.

    Exits with an error on PLUGINOBJECTS under a condition that is not in CONDITIONS, or on an
    object that matches several .cpp files.
    """
    text = git("show", "%s:Bundle/Makefile" % tag).replace("\\\n", " ")
    stems, stack = [], []  # whether each open conditional is on (None: not in CONDITIONS)
    for line in text.splitlines():
        cond = re.sub(r"\s", "", line)
        if cond.startswith(("ifeq", "ifneq", "ifdef", "ifndef")):
            stack.append(CONDITIONS.get(cond))
        elif cond == "else" and stack:
            stack[-1] = None if stack[-1] is None else not stack[-1]
        elif cond == "endif" and stack:
            stack.pop()
        else:
            m = re.match(r"\s*PLUGINOBJECTS\s*\+?=(.*)$", line)
            if m and None in stack:
                sys.exit("released-versions.py: %s:Bundle/Makefile: PLUGINOBJECTS under a"
                         " condition that is not in CONDITIONS: %r" % (tag, line.strip()))
            if m and all(stack):
                stems += [w[:-2] for w in m.group(1).split() if w.endswith(".o")]
    by_stem = {}
    for f in files:
        by_stem.setdefault(os.path.basename(f)[:-4], []).append(f)
    for s in stems:
        if len(by_stem.get(s, [])) > 1:
            sys.exit("released-versions.py: %s: %s.o matches %s" % (tag, s, " ".join(by_stem[s])))
    # (the objects of the submodules, SupportExt and OpenFX-IO, are not in the tree: no plug-in)
    return [f for s in stems for f in by_stem.get(s, [])]


def cmake_sources(tag, tree):
    """Returns the .cpp files of the Arena target of CMakeLists.txt that the release built.

    Its sources are the words of set(SOURCES ...) and list(APPEND SOURCES ...), and those of
    the object libraries (add_library(name OBJECT ...)) that target_link_libraries(Arena ...)
    links. Exits with an error on one of these under an if() condition that is not in
    CMAKE_CONDITIONS, on a .cpp file that is neither in the tree nor in a submodule, and when
    Arena gets other sources (target_sources(Arena ...), a .cpp in add_ofx_plugin(Arena ...),
    no ${SOURCES} there, or no add_ofx_plugin(Arena ...)).
    """
    text = re.sub(r'"(?:\\.|[^"\\])*"|#[^\n]*',
                  lambda m: m.group(0) if m.group(0)[0] == '"' else "",
                  git("show", "%s:CMakeLists.txt" % tag))
    words, objects, linked = [], {}, []
    stack = []  # [whether the branch is on (None: not in CMAKE_CONDITIONS), whether one was]
    for m in re.finditer(r"\b(\w+)\s*\(((?:[^()]|\([^()]*\))*)\)", text):
        cmd, args = m.group(1).lower(), m.group(2)
        cond = CMAKE_CONDITIONS.get(" ".join(args.split()))
        if cmd == "if":
            stack.append([cond, bool(cond)])
        elif cmd in ("elseif", "else") and stack:
            on, done = stack[-1]
            if on is None:
                pass  # an unknown chain stays unknown
            elif done:
                on = False
            elif cmd == "elseif":
                on = cond
            else:
                on = True
            stack[-1] = [on, done or bool(on)]
        elif cmd == "endif" and stack:
            stack.pop()
        else:
            a = args.split()
            plugin = "${SOURCES}" in a and not any(w.endswith(".cpp") for w in a)
            if a[:1] == ["Arena"] and (cmd == "target_sources"
                                       or cmd == "add_ofx_plugin" and not plugin):
                sys.exit("released-versions.py: %s:CMakeLists.txt: %s(%s): Arena's sources are"
                         " not only ${SOURCES} and its object libraries" % (tag, cmd, " ".join(a)))
            if (cmd == "set" and a[:1] == ["SOURCES"]
                    or cmd == "list" and a[:2] == ["APPEND", "SOURCES"]
                    or cmd == "add_library" and a[1:2] == ["OBJECT"]
                    or cmd == "target_link_libraries" and a[:1] == ["Arena"]):
                if None in [on for on, _ in stack]:
                    sys.exit("released-versions.py: %s:CMakeLists.txt: %s(%s) under a condition"
                             " that is not in CMAKE_CONDITIONS" % (tag, cmd, " ".join(a)))
                if all(on for on, _ in stack):
                    if cmd == "add_library":
                        objects[a[0]] = a[2:]
                    elif cmd == "target_link_libraries":
                        linked += a[1:]
                    else:
                        words += a
    if stack:
        sys.exit("released-versions.py: %s:CMakeLists.txt: an if() without endif()" % tag)
    if not re.search(r"\badd_ofx_plugin\s*\(\s*Arena\s", text):
        sys.exit("released-versions.py: %s:CMakeLists.txt: no add_ofx_plugin(Arena ...)" % tag)
    words += [w for name in linked for w in objects.get(name, [])]
    cpp = []
    for f in (w for w in words if w.endswith(".cpp")):
        if f in tree:
            cpp.append(f)
        elif not any(f.startswith(d + "/") for d in tree):  # a submodule's file: no plug-in
            sys.exit("released-versions.py: %s:CMakeLists.txt: %s is not in the tree" % (tag, f))
    return cpp


class Source:
    """A source file at the tag, with its #defines and those of the headers it includes."""

    def __init__(self, tag, path, tree):
        self.tag, self.tree = tag, tree
        self.defines = {}
        self.text = self.read(path, set())

    def read(self, path, seen):
        """Returns the text of path without comments; collects its and its includes' #defines."""
        seen.add(path)
        text = strip_comments(git("show", "%s:%s" % (self.tag, path)))
        for m in re.finditer(r'^\s*#\s*include\s*"([^"]+)"', text, re.M):
            inc = os.path.normpath(os.path.join(os.path.dirname(path), m.group(1)))
            if inc not in self.tree:
                # found through an include directory (-I): the one file of the tree with that path
                found = [f for f in self.tree if f.endswith("/" + m.group(1))]
                inc = found[0] if len(found) == 1 else None
            if inc and inc not in seen:
                self.read(inc, seen)
        for m in re.finditer(r"^\s*#\s*define\s+(\w+)[ \t]+([^\n]*)", text, re.M):
            self.defines.setdefault(m.group(1), set()).add(m.group(2).strip())
        return text

    def value(self, expr, depth=0):
        """Returns the value of a string or integer expression: literals and macros.

        Raises:
            ValueError: a token is not a literal or a macro, a macro has several different
                definitions or loops, or the tokens do not make one value.
        """
        if depth > 20:
            raise ValueError("macro loop: " + expr)
        out = []
        for tok in re.findall(r'"(?:\\.|[^"\\])*"|\w+|\S', expr.strip()):
            if tok[0] == '"':
                out.append(tok[1:-1])
            elif tok.isdigit():
                out.append(int(tok))
            elif tok in self.defines:
                if len(self.defines[tok]) > 1:
                    raise ValueError("several definitions of %s: %s"
                                     % (tok, " | ".join(sorted(self.defines[tok]))))
                out.append(self.value(next(iter(self.defines[tok])), depth + 1))
            elif tok in "()":
                continue
            else:
                raise ValueError("cannot evaluate %r in %r" % (tok, expr))
        if len(out) == 1:
            return out[0]
        if all(isinstance(v, str) for v in out):
            return "".join(out)
        raise ValueError("cannot evaluate " + expr)


def debug_only(text, pos):
    """Returns whether pos is inside an #if block that only debug builds compile.

    "#ifdef DEBUG" and "#if defined(DEBUG)" are debug-only, their #else is not; the #else of
    "#ifndef DEBUG" and "#if !defined(DEBUG)" is. Any other condition that does not name DEBUG
    (NDEBUG included) is taken as compiled.

    Raises:
        ValueError: pos is under "#if 0" ("#if (0)", "#if false"), in the #else or #elif of
            "#ifndef DEBUG", or under any other condition that names DEBUG (#elif included).
    """
    # one entry per open block: "debug" (debug builds only), "ndebug" (#ifndef DEBUG), "else"
    # (its #else or #elif), "zero" (#if 0), "unknown" (another DEBUG condition), or None (any
    # other condition); "else", "zero" and "unknown" raise
    defined = r"defined\s*(?:\(\s*DEBUG\s*\)|\s+DEBUG)"
    stack = []
    for m in re.finditer(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b([^\n]*)",
                         text[:pos], re.M):
        kind, cond = m.group(1), m.group(2).strip()
        state = None
        if re.search(r"\bDEBUG\b", cond):
            if (kind == "ifdef" and cond == "DEBUG"
                    or kind == "if" and re.fullmatch(defined, cond)):
                state = "debug"
            elif (kind == "ifndef" and cond == "DEBUG"
                  or kind == "if" and re.fullmatch(r"!\s*" + defined, cond)):
                state = "ndebug"
            else:
                state = "unknown"
        elif kind in ("if", "elif") and re.fullmatch(r"\(?\s*(?:0|false)\s*\)?", cond):
            state = "zero"
        if kind in ("if", "ifdef", "ifndef"):
            stack.append(state)
        elif kind in ("elif", "else") and stack:
            if stack[-1] in ("ndebug", "else"):
                stack[-1] = "else"
            elif stack[-1] == "unknown" or state == "unknown":
                stack[-1] = "unknown"
            else:
                stack[-1] = state if kind == "elif" else None
        elif kind == "endif" and stack:
            stack.pop()
    for bad, why in (("zero", "#if 0"), ("else", "the #else of #ifndef DEBUG"),
                       ("unknown", "a condition on DEBUG of another form")):
        if bad in stack:
            raise ValueError("registration under " + why)
    return "debug" in stack


def plugins(tag):
    """Returns {identifier: highest major} of the bundle of the release build at tag."""
    tree = git("ls-tree", "-r", "--name-only", tag).splitlines()
    if "Bundle/Makefile" in tree:  # the releases built with make (2.5.0 and before)
        sources = makefile_sources(tag, [f for f in tree if f.endswith(".cpp")])
    else:
        sources = cmake_sources(tag, tree)
    return scan(tag, tree, sorted(set(sources)))


def scan(tag, tree, sources):
    """Returns {identifier: highest major} of the factory registrations in sources, at tag.

    Exits with an error on a declaration that it cannot find or evaluate.
    """
    majors = {}
    for path in sources:
        src = Source(tag, path, tree)
        for m in re.finditer(r"\bmRegisterPluginFactoryInstance\s*\(\s*(\w+)\s*\)", src.text):
            name = m.group(1)
            try:
                if debug_only(src.text, m.start()):
                    continue
            except ValueError as e:
                sys.exit("released-versions.py: %s:%s: %s: %s" % (tag, path, name, e))
            # "[static] Factory p(identifier, major, minor);", or a versioned factory
            # (mDeclarePluginFactoryVersioned): "[static] Factory<major> p(identifier, minor);"
            decl = list(re.finditer(r"^\s*(?:static\s+)?[\w:]+\s*(?:<([^;(]*)>)?\s*"
                                    r"\b%s\s*\(([^;]*)\)\s*;" % name,
                                    src.text[:m.start()], re.M))
            if not decl:
                sys.exit("released-versions.py: %s:%s: no declaration of %s" % (tag, path, name))
            targs, args = decl[-1].group(1), split_args(decl[-1].group(2))
            try:
                pid = src.value(args[0])
                major = src.value(args[1] if len(args) == 3 else split_args(targs or "")[-1])
            except (ValueError, IndexError) as e:
                sys.exit("released-versions.py: %s:%s: %s: %s" % (tag, path, name, e))
            if not isinstance(pid, str) or not isinstance(major, int):
                sys.exit("released-versions.py: %s:%s: %s: bad identifier or major %r %r"
                         % (tag, path, name, pid, major))
            majors[pid] = max(major, majors.get(pid, major))
    return majors


def split_args(text):
    """Returns the top-level arguments of text (commas in parentheses or strings are kept)."""
    args, depth, cur = [], 0, ""
    for tok in re.findall(r'"(?:\\.|[^"\\])*"|[(),]|[^"(),]+', text):
        if tok == "," and depth == 0:
            args.append(cur)
            cur = ""
            continue
        depth += {"(": 1, ")": -1}.get(tok, 0)
        cur += tok
    return args + [cur]


def main():
    """Prints the file for the tag of the command line, or the default tag."""
    if len(sys.argv) > 2 or (len(sys.argv) == 2 and sys.argv[1].startswith("-")):
        sys.exit("usage: released-versions.py [TAG]")
    tag = sys.argv[1] if len(sys.argv) == 2 else default_tag()
    if subprocess.run(("git", "-C", TOP, "rev-parse", "--verify", "--quiet", tag + "^{commit}"),
                      capture_output=True).returncode != 0:
        sys.exit("released-versions.py: no tag %s (git fetch --tags)" % tag)
    majors = plugins(tag)
    date = git("log", "-1", "--format=%cs", tag).strip()
    sys.stdout.reconfigure(newline="\n")
    print("# release %s %s" % (tag, date))
    print("# The highest major of each plug-in identifier in the release (its Arena bundle),")
    print("# read by the ctest test regression_plugin_majors. Generated by"
          " .github/tools/released-versions.py:")
    print("# after each release, regenerate it (.github/tools/released-versions.py >")
    print("# tests/released-versions.txt) and commit it.")
    for pid in sorted(majors):
        print("%s %d" % (pid, majors[pid]))


if __name__ == "__main__":
    main()
