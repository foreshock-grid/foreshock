import re
import sys

PATTERNS = {
    ".rs": re.compile(r"^\s*(?:pub(?:\([^)]*\))?\s+)?(?:async\s+|const\s+|unsafe\s+|extern\s+\"C\"\s+)*(fn|struct|enum|trait|impl|mod|type|const|static)\b"),
    ".ts": re.compile(r"^\s*(?:export\s+)?(?:default\s+)?(?:async\s+)?(function|class|interface|type|enum|const)\b"),
    ".tsx": re.compile(r"^\s*(?:export\s+)?(?:default\s+)?(?:async\s+)?(function|class|interface|type|enum|const)\b"),
    ".py": re.compile(r"^\s*(?:async\s+)?(def|class)\b"),
}
CPP = re.compile(
    r'^(?:extern "C" |static |inline |constexpr |template ?<[^>]*> ?)*'
    r"(?:(?:class|struct|enum class|enum|namespace) \w+|[\w:<>,\*& ]+?[\s\*&](\w[\w:~]*)\s*\()"
)


def matches(ext, line):
    if ext in PATTERNS:
        return PATTERNS[ext].match(line)
    if not line or line[0] in " \t#/{}" or line.endswith(";"):
        return False
    return CPP.match(line)


def main():
    path = sys.argv[1]
    flt = sys.argv[2].lower() if len(sys.argv) > 2 else None
    ext = path[path.rfind("."):].lower()
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    for i, line in enumerate(lines):
        if not matches(ext, line):
            continue
        out = f"{i + 1}: " + re.sub(r"\s+", " ", line.split("{")[0]).strip()[:100]
        if flt is None or flt in out.lower():
            print(out)


main()
