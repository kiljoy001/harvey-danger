#!/usr/bin/env python3
"""Bundle a small JavaScript project into one script for vp98.

vp98 runs one script per job, so a project is flattened here rather than
loaded at run time.  The output is a self-contained IIFE that also runs
under node (needs a `print` shim there) and d8.

Supported (single-line statements, the common cases):
  - CommonJS: require("./x"), module.exports, exports.name
  - ESM imports: default, named, namespace, side-effect
  - ESM exports: default, named declarations, export {..}, export {..} from,
    export * from

Not supported: multiline import/export clauses, dynamic import(), top-level
await, live bindings, package exports maps.

    python3 util/v8/vp98/bundle.py project/main.js -o build/bundle.js
"""
import argparse
import json
import os
import re
import sys
from pathlib import Path

IMPORT_FROM = re.compile(
    r"""^\s*import\s+(?P<clause>[^;'"]+?)\s+from\s+['"](?P<spec>[^'"]+)['"]\s*;?\s*$""")
IMPORT_BARE = re.compile(
    r"""^\s*import\s+['"](?P<spec>[^'"]+)['"]\s*;?\s*$""")
EXPORT_DEFAULT = re.compile(r"^\s*export\s+default\s+(?P<rest>.*?)\s*;?\s*$")
EXPORT_DECL = re.compile(
    r"^\s*export\s+(?P<kind>const|let|var|function|class|async\s+function)\s+(?P<rest>.*)$")
EXPORT_LIST = re.compile(
    r"""^\s*export\s*\{(?P<names>[^}]*)\}\s*(?:from\s*['"](?P<spec>[^'"]+)['"])?\s*;?\s*$""")
EXPORT_STAR = re.compile(
    r"""^\s*export\s*\*\s*from\s*['"](?P<spec>[^'"]+)['"]\s*;?\s*$""")
REQUIRE = re.compile(r"""require\(\s*['"]([^'"]+)['"]\s*\)""")
NAME = re.compile(r"^[A-Za-z_$][A-Za-z0-9_$]*$")


class BundleError(Exception):
    pass


def parse_clause(clause):
    """Return (default, namespace, [(imported, local)]) for an import clause."""
    default = None
    namespace = None
    named = []
    clause = clause.strip()

    m = re.match(r"^([A-Za-z_$][\w$]*)\s*(?:,\s*(.*))?$", clause)
    if m and not clause.startswith("{"):
        default = m.group(1)
        clause = (m.group(2) or "").strip()
    if clause.startswith("*"):
        m = re.match(r"^\*\s+as\s+([A-Za-z_$][\w$]*)$", clause)
        if not m:
            raise BundleError(f"bad namespace import: {clause}")
        namespace = m.group(1)
    elif clause.startswith("{"):
        m = re.match(r"^\{(.*)\}$", clause)
        if not m:
            raise BundleError(f"bad named import: {clause}")
        for item in m.group(1).split(","):
            item = item.strip()
            if not item:
                continue
            parts = re.split(r"\s+as\s+", item)
            imported = parts[0].strip()
            local = parts[1].strip() if len(parts) > 1 else imported
            if not NAME.match(local):
                raise BundleError(f"bad imported name: {item}")
            named.append((imported, local))
    elif clause:
        raise BundleError(f"bad import clause: {clause}")
    return default, namespace, named


def find_file(base):
    cands = [base, base + ".js", base + ".mjs", base + ".cjs",
             os.path.join(base, "index.js"), os.path.join(base, "index.mjs"),
             os.path.join(base, "index.cjs")]
    for c in cands:
        if os.path.isfile(c):
            return os.path.realpath(c)
    pj = os.path.join(base, "package.json")
    if os.path.isfile(pj):
        with open(pj) as f:
            data = json.load(f)
        for key in ("module", "main"):
            if key in data:
                return find_file(os.path.join(base, data[key]))
    return None


def resolve(spec, importer, root):
    if spec.startswith("."):
        base = os.path.normpath(os.path.join(os.path.dirname(importer), spec))
    elif spec.startswith("/"):
        base = os.path.normpath(spec)
    else:
        base = os.path.join(root, "node_modules", spec)
    path = find_file(base)
    if path is None:
        raise BundleError(f"cannot resolve {spec!r} from {importer}")
    real_root = os.path.realpath(root)
    if os.path.commonpath([real_root, path]) != real_root:
        raise BundleError(f"{spec!r} resolves outside the project root")
    return path


def transform_esm(code, spec_to_id):
    """Turn the supported ESM statements into CommonJS calls.

    spec_to_id maps an import specifier to its module id, so the transform
    can emit `require("id")` directly.
    """
    out = []
    exported = []
    deferred = []

    def req(spec):
        return f'require("{spec_to_id[spec]}")'

    for line in code.splitlines():
        m = EXPORT_STAR.match(line)
        if m:
            tmp = "__exp"
            out.append(f'var {tmp} = {req(m.group("spec"))};')
            out.append(f'for (var __k in {tmp}) if (__k !== "default") exports[__k] = {tmp}[__k];')
            continue

        m = EXPORT_LIST.match(line)
        if m:
            names = []
            for item in m.group("names").split(","):
                item = item.strip()
                if not item:
                    continue
                parts = re.split(r"\s+as\s+", item)
                local = parts[0].strip()
                public = parts[1].strip() if len(parts) > 1 else local
                names.append((local, public))
            if m.group("spec"):
                tmp = "__re"
                out.append(f'var {tmp} = {req(m.group("spec"))};')
                for local, public in names:
                    out.append(f'exports["{public}"] = {tmp}["{local}"];')
            else:
                for local, public in names:
                    out.append(f'exports["{public}"] = {local};')
            continue

        m = EXPORT_DEFAULT.match(line)
        if m:
            rest = m.group("rest")
            dm = re.match(r"^(?:async\s+)?function\s+([A-Za-z_$][\w$]*)", rest)
            cm = re.match(r"^class\s+([A-Za-z_$][\w$]*)", rest)
            if dm:
                out.append(rest)
                deferred.append(f'exports.default = {dm.group(1)};')
            elif cm:
                out.append(rest)
                deferred.append(f'exports.default = {cm.group(1)};')
            else:
                out.append(f"exports.default = {rest};")
            continue

        m = EXPORT_DECL.match(line)
        if m:
            kind = m.group("kind")
            body = m.group("rest")
            out.append(f"{kind} {body}")
            target = body
            if kind in ("function", "class") or kind.startswith("async"):
                nm = re.match(r"([A-Za-z_$][\w$]*)", target)
                if nm:
                    exported.append(nm.group(1))
            else:
                # const/let/var: simple comma-separated names only
                for decl in target.split(","):
                    nm = re.match(r"\s*([A-Za-z_$][\w$]*)", decl)
                    if nm and NAME.match(nm.group(1)):
                        exported.append(nm.group(1))
            continue

        m = IMPORT_FROM.match(line)
        if m:
            default, namespace, named = parse_clause(m.group("clause"))
            spec = m.group("spec")
            if default and (namespace or named):
                tmp = "__imp"
                out.append(f'var {tmp} = {req(spec)};')
                out.append(f'var {default} = {tmp}.default;')
                src = tmp
            elif default:
                out.append(f'var {default} = {req(spec)}.default;')
                src = None
            elif namespace:
                out.append(f'var {namespace} = {req(spec)};')
                src = None
            else:
                src = req(spec)
            if named:
                if src is None:
                    src = req(spec)
                out.append(";".join(
                    f'var {local} = {src}["{imported}"]'
                    for imported, local in named) + ";")
            continue

        m = IMPORT_BARE.match(line)
        if m:
            out.append(req(m.group("spec")) + ";")
            continue

        out.append(line)

    for name in exported:
        out.append(f'exports["{name}"] = {name};')
    out.extend(deferred)
    return "\n".join(out)


def collect_requires(code):
    return sorted(set(REQUIRE.findall(code)))


def bundle(entry, root, output, allow_outside=False):
    entry = os.path.realpath(entry)
    root = os.path.realpath(root)
    modules = {}
    order = []
    seen = set()

    def load(path):
        if path in seen:
            return
        seen.add(path)
        with open(path, encoding="utf-8") as f:
            code = f.read()
        # Specifiers used by ESM statements, resolved before the transform
        # so it can emit module ids directly.
        specs = []
        esm = False
        for line in code.splitlines():
            for rx in (IMPORT_FROM, IMPORT_BARE, EXPORT_LIST, EXPORT_STAR):
                m = rx.match(line)
                if m:
                    esm = True
                    if m.group("spec"):
                        specs.append(m.group("spec"))
            if re.match(r"^\s*export\s", line):
                esm = True
        ids = {}
        for spec in specs:
            target = resolve(spec, path, root)
            ids[spec] = os.path.relpath(target, root).replace(os.sep, "/")
        for spec in specs:
            load(resolve(spec, path, root))
        if esm:
            code = transform_esm(code, ids)
        # require() calls: original CJS ones need resolving; the transform
        # already replaced import specifiers with ids.
        known = set(ids.values())
        deps = collect_requires(code)
        for spec in deps:
            if spec in known:
                continue
            target = resolve(spec, path, root)
            real_root = os.path.realpath(root)
            if not allow_outside and os.path.commonpath(
                    [real_root, target]) != real_root:
                raise BundleError(f"{spec!r} resolves outside {root}")
            newid = os.path.relpath(target, root).replace(os.sep, "/")
            code = code.replace(f'require("{spec}")',
                                f'require("{newid}")')
            code = code.replace(f"require('{spec}')",
                                f'require("{newid}")')
            known.add(newid)
            load(target)
        for spec in known:
            load(os.path.realpath(os.path.join(root, spec)))
        mid = os.path.relpath(path, root).replace(os.sep, "/")
        modules[mid] = code
        order.append(mid)

    load(entry)
    entry_id = os.path.relpath(entry, root).replace(os.sep, "/")

    parts = ["(function(){", '"use strict";',
             "var __mods = Object.create(null);",
             "var __cache = Object.create(null);",
             "function __def(id, fn){ __mods[id] = fn; }",
             "function __require(id){",
             "  if (__cache[id]) return __cache[id].exports;",
             "  var m = { exports: {} };",
             "  __cache[id] = m;",
             "  if (!__mods[id]) throw new Error('module not found: ' + id);",
             "  __mods[id](m, m.exports, __require);",
             "  return m.exports;",
             "}"]
    for mid in order:
        code = modules[mid]
        parts.append(f'__def({json.dumps(mid)}, function(module, exports, require){{')
        parts.append(code)
        parts.append("});")
    parts.append(f'__require({json.dumps(entry_id)});')
    parts.append("})();")
    text = "\n".join(parts) + "\n"
    Path(output).parent.mkdir(parents=True, exist_ok=True)
    Path(output).write_text(text)
    return entry_id, order, len(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("entry")
    ap.add_argument("-o", "--output", default="bundle.js")
    ap.add_argument("-r", "--root", default=None,
                    help="project root (default: the entry's directory)")
    args = ap.parse_args()
    root = args.root or os.path.dirname(os.path.abspath(args.entry))
    try:
        entry_id, order, size = bundle(args.entry, root, args.output)
    except BundleError as e:
        sys.exit(f"bundle: {e}")
    print(f"bundled {entry_id}: {len(order)} modules, {size} bytes -> {args.output}")


if __name__ == "__main__":
    main()
