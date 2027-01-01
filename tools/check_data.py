#!/usr/bin/env python3
"""Checks the game data under Resources/ against what the C++ source expects.

Usage (from the repo root):
  python3 tools/check_data.py [--strict] [--quiet] [--unused] [--root DIR] [paths...]

  --strict   text that is too long is an ERROR instead of a WARNING
  --quiet    print errors and the final count only
  --unused   also show what is wrong in unused files: LEGACY_FILES below, and the
             maps which the player can't get to (they are only counted otherwise)
  --root     check another tree that holds Source/ and Resources/
  paths      only report findings in these files or directories
             (all data is always loaded, since the files refer to each other)

Exit status: 0 without errors, 1 with at least one ERROR, 2 for wrong usage.

The list of commands, their arguments and the map properties the game needs are
read from Source/ every time, so new commands need no change here.

Adding a check: write `def check_something(data, report)` and add it to CHECKS.
"""

import argparse
import json
import os
import re
import sys
import xml.etree.ElementTree as ElementTree
from collections import defaultdict

# --------------------------------------------------------------------------
# Settings which later work is expected to extend
# --------------------------------------------------------------------------

MAX_WORDS_PER_LINE = 12
MAX_LINES_PER_NODE = 3

# Unused files. They must be valid JSON/XML, but the text rules don't apply to
# them, and their other errors are only warnings, shown with --unused. Relative
# to Resources/; an entry that ends with "/" covers the whole directory.
LEGACY_FILES = [
    "Data/dialogue/sven_a_near_escape_0.json",
    "Data/dialogue/sven_the_hunters_heart_0.json",
    "Map/NightForest/",
]

# Flags which the C++ code sets or computes. Names found as string literals in
# StoryFlags.* are added to these automatically (see find_source_flags).
# <id> in "hearts_<id>" is checked against the friendship ids of the characters, and
# "today_<key>" needs a `markdaily <key>` somewhere.
VIRTUAL_FLAGS = ["day", "hour", "in_riverside", "joanna_following", "inn_room_rented"]
VIRTUAL_FLAG_PREFIXES = ["hearts_", "today_"]

# JSON keys (and tmx property names) by meaning, no matter which file they are in.
COMMAND_KEYS = re.compile(r"^(exec|cmds?|commands?)$|Cmds?$", re.I)
CONDITION_KEYS = re.compile(r"condition$", re.I)
# Each string is shown as one line: the limit applies to the whole string.
LINE_KEYS = re.compile(r"^(title|lines|controlHintText)$|(repl(y|ies)|greetings?|hints?)$|^(loved|liked|neutral|disliked|alreadyGiven)$", re.I)
# Longer text in a menu: the limit applies to each sentence.
SENTENCE_KEYS = re.compile(r"(desc|description|bio)$", re.I)

RESOURCE_DIRS = ("Data", "Map", "Texture", "Sfx", "Music", "Font")
RESOURCE_PATH = re.compile(r"^(%s)/" % "|".join(RESOURCE_DIRS))
DIRECTORY_KEYS = re.compile(r"(Dir|DirPath)$|^parallaxBackground$")

# Who speaks the NPC's lines, by the start of the dialogue file's name.
# The player's lines are always spoken by Sorin, a man.
MAN, WOMAN, UNKNOWN = "man", "woman", "unknown"
SPEAKERS = {
    "bard": MAN, "blacksmith": MAN, "innkeeper": MAN, "inn_guest1": MAN, "inn_guest3": MAN,
    "meat_vendor": MAN, "sven": MAN, "ancient_vampire": MAN,
    "inn_guest2": WOMAN, "magic_vendor": WOMAN, "female_villager": WOMAN, "joanna": WOMAN,
    "traveling_merchant": UNKNOWN, "riverside_pilgrim": UNKNOWN,
}
SELF_REFERENCES = {  # what a speaker of this gender wouldn't say
    WOMAN: re.compile(r"\bmy wife\b|\bI(?: am|'m) (?:just |only )?an? (?:\w+ )?(?:man|father|husband)\b", re.I),
    MAN: re.compile(r"\bmy husband\b|\bI(?: am|'m) (?:just |only )?an? (?:\w+ )?(?:woman|mother|wife)\b", re.I),
}
FORMS_OF_ADDRESS = {  # what nobody would call a listener of this gender
    WOMAN: re.compile(r"\b(sir|lad|mister)\b", re.I),
    MAN: re.compile(r"\b(lass|ma'am|madam|milady)\b", re.I),
    UNKNOWN: re.compile(r"\b(sir|lad|mister|lass|ma'am|madam|milady)\b", re.I),
}
GENDERLESS_NAMES = re.compile(r"\b(Wren|merchant)\b", re.I)
GENDERED_WORDS = re.compile(r"\b(he|she|him|her|his|hers|man|woman|sir|lad|lass)\b", re.I)

OLD_NAMES = {"Adalbjorg": "Adalbjorn"}

# --------------------------------------------------------------------------
# Report
# --------------------------------------------------------------------------

ERROR, WARNING = "ERROR", "WARNING"


class Report:
    def __init__(self, strict, show_unused, only_paths):
        self.strict = strict
        self._show_unused = show_unused
        self._hidden = set()
        self._only_paths = only_paths
        self._findings = defaultdict(dict)  # {section: {(level, file, message): None}}, ordered
        self._summaries = []  # [(file, line)]
        self.section = ""
        self.is_legacy = lambda file: False

    def _is_wanted(self, file):
        return not self._only_paths or any(
            file == p or file.startswith(p.rstrip("/") + "/") for p in self._only_paths)

    def _add(self, level, file, message):
        if not self._is_wanted(file):
            return
        if level == WARNING and self.is_legacy(file) and not self._show_unused:
            self._hidden.add((file, message))
        else:
            self._findings[self.section][(level, file, message)] = None

    def error(self, file, message):
        if self.is_legacy(file):
            self._add(WARNING, file, message + " (unused file)")
        else:
            self._add(ERROR, file, message)

    def syntax_error(self, file, message):
        self._add(ERROR, file, message)  # applies to unused files too

    def warning(self, file, message):
        self._add(WARNING, file, message)

    def text_rule(self, file, message):
        self._add(ERROR if self.strict else WARNING, file, message)

    def summary(self, file, line):
        if self._is_wanted(file):
            self._summaries.append(line)

    def finish(self, quiet):
        counts = {ERROR: 0, WARNING: 0}
        for section, findings in self._findings.items():
            shown = sorted(f for f in findings if f[0] == ERROR or not quiet)
            if shown:
                print("== %s ==" % section)
            for level, file, message in shown:
                print("%s %s: %s" % (level, file, message))
            if shown:
                print()
            for level, _, _ in findings:
                counts[level] += 1
        if self._summaries and not quiet:
            print("== Text per file ==")
            print("\n".join(self._summaries))
            print()
        if not quiet:
            print("== Findings per check ==")
            for section, findings in self._findings.items():
                levels = [f[0] for f in findings]
                print("%-22s %3d errors %4d warnings" % (section, levels.count(ERROR), levels.count(WARNING)))
            print()
            if self._hidden:
                print("%d findings in %d unused files are hidden, see them with --unused\n"
                      % (len(self._hidden), len({file for file, _ in self._hidden})))
        print("Total: %d errors, %d warnings" % (counts[ERROR], counts[WARNING]))
        return 1 if counts[ERROR] else 0


# --------------------------------------------------------------------------
# Rebuild what the C++ code does
# --------------------------------------------------------------------------

def parse_args(s):
    """Same as string_util::parseArgs: quotes group words and can't be nested."""
    args = []
    for i, part in enumerate(s.split('"')):
        if i % 2:
            args += [part] if part else []
        else:
            args += [token for token in part.split(" ") if token]
    return args


def split_cmds(s):
    """Same as string_util::parseCmds: splits at every ';', even inside quotes."""
    return [cmd.strip(" \n\r\t") for cmd in s.split(";") if cmd]


INT = re.compile(r"^-?\d+$")
FLAG_NAME = re.compile(r"^[a-z0-9_]+$")
OPERATORS = {"eq", "ne", "lt", "le", "gt", "ge", "==", "!=", "<", "<=", ">", ">="}


def parse_condition(condition):
    """Same grammar as StoryFlags::tryEvaluate. Returns (flag names, error or None)."""
    tokens = condition.split()
    if not tokens:
        return [], None
    if len(tokens) % 4 != 3:
        return [], "expected '<flag> <op> <int>', joined by ' && '"
    names = []
    for i in range(0, len(tokens), 4):
        if i and tokens[i - 1] != "&&":
            return names, "expected '&&' instead of '%s'" % tokens[i - 1]
        name, op, value = tokens[i:i + 3]
        if not FLAG_NAME.match(name):
            return names, "invalid flag name '%s'" % name
        if op not in OPERATORS:
            return names, "unknown operator '%s'" % op
        if not INT.match(value):
            return names, "'%s' is not an integer" % value
        names.append(name)
    return names, None


class CommandSpec:
    """One command, as described by its Usage string, e.g. "<quest> <stageIdx>"."""

    def __init__(self, name, usage, rejects_extra_args):
        self.name = name
        self.usage = usage  # None if there's no Usage string
        self.rejects_extra_args = rejects_extra_args
        self.params = re.findall(r"[<\[]([^>\]]+)[>\]]", usage or "")
        self.num_required = len(re.findall(r"<[^>]+>", usage or ""))
        last = self.params[-1] if self.params else ""
        # `checkflag` joins all of its arguments into one condition.
        self.is_variadic = last.endswith("...") or last == "condition"

    def param(self, i):
        """The name of the i-th argument (from 0), without the dots."""
        if i < len(self.params):
            return self.params[i].rstrip(".")
        return self.params[-1].rstrip(".") if self.is_variadic else ""


class Source:
    """What we need to know about the C++ code."""

    def __init__(self, root):
        self.text = ""
        self.files = {}
        for directory, _, names in os.walk(os.path.join(root, "Source")):
            for name in sorted(names):
                if name.endswith((".h", ".cc", ".cpp")):
                    path = os.path.join(directory, name)
                    with open(path, encoding="utf-8", errors="replace") as f:
                        code = re.sub(r"/\*.*?\*/", "", f.read(), flags=re.S)
                    code = re.sub(r"(^|\s)//[^\n]*", r"\1", code)
                    self.files[os.path.relpath(path, root)] = code
        self.text = "\n".join(self.files.values())
        self.commands = self._find_commands()
        self.required_properties = self._find_required_properties()
        match = re.search(r'kNewGameInitialMap\s*=\s*kMapDir\s*/\s*"([^"]+)"', self.text)
        self.initial_map = "Map/" + match.group(1) if match else None

    def _code_of(self, file_name):
        return "\n".join(code for path, code in self.files.items() if os.path.basename(path) == file_name)

    def _find_commands(self):
        header = self._code_of("CommandHandler.h")
        code = self._code_of("CommandHandler.cc")
        names = dict(re.findall(r'constexpr\s+char\s+(k\w+)\[\]\s*=\s*"([^"]+)"', header))
        handlers = dict(re.findall(r"\{\s*cmd::(k\w+)\s*,\s*&CommandHandler::(\w+)\s*\}", code))
        bodies = dict(re.findall(r"^void CommandHandler::(\w+)\([^\n]*\{\n(.*?)^\}", code, re.M | re.S))

        commands = {}
        for constant, name in names.items():
            if constant not in handlers:
                continue  # declared, but `handle` doesn't know it
            body = bodies.get(handlers[constant], "")
            usage = re.search(r'"Usage: %s ?([^"]*)"', body)
            commands[name] = CommandSpec(name, usage.group(1) if usage else None,
                                         bool(re.search(r"args\.size\(\)\s*(!=|>)\s*\d", body)))
        return commands

    def _find_required_properties(self):
        """{layer: properties} that GameMap reads with at(), which throws if one is missing."""
        ret = defaultdict(set)
        for body in re.findall(r"^void GameMap::create\w+\(\) \{\n(.*?)^\}", self._code_of("GameMap.cc"), re.M | re.S):
            layer = re.search(r'getObjects\("(\w+)"\)', body)
            if not layer:
                continue
            optional = set(re.findall(r'contains\("(\w+)"\)', body))
            required = set(re.findall(r'valMap\.at\("(\w+)"\)', body))
            ret[layer.group(1)] |= required - optional - {"x", "y", "width", "height"}
        return ret

    def has_literal(self, s):
        return '"%s"' % s in self.text


class Command:
    """One command found in the data, maybe nested in another one."""

    def __init__(self, file, where, args, raw):
        self.file, self.where, self.args, self.raw = file, where, args, raw
        self.name = args[0] if args else ""


class Data:
    """All data files, and everything the checks look for in them."""

    def __init__(self, root):
        self.root = root
        self.res = os.path.join(root, "Resources")
        self.source = Source(root)
        self.syntax_errors = []  # [(file, message)]
        self.duplicate_keys = []  # [(file, key)]
        self.paths = set()  # everything in Resources, relative to it
        self._scan_paths()

        self.jsons = {f: self._load_json(f) for f in self._find("Data", ".json")}
        self.maps = {f: self._load_map(f) for f in self._find("Map", ".tmx")}
        self.jsons = {f: j for f, j in self.jsons.items() if j is not None}
        self.maps = {f: m for f, m in self.maps.items() if m is not None}
        self.quests = self._load_quests_list()
        self.aliases = self._load_map_aliases()

        self.commands = []  # [Command], with nested ones
        self.unbalanced = []  # [(file, where, raw)]
        self.conditions = []  # [(file, where, condition)]
        self._collect()
        self.reachable_maps = self._find_reachable_maps()

    # Loading

    def _scan_paths(self):
        for top in RESOURCE_DIRS:
            for directory, dirs, files in os.walk(os.path.join(self.res, top)):
                rel = os.path.relpath(directory, self.res).replace(os.sep, "/")
                self.paths.add(rel)
                self.paths.update(rel + "/" + name for name in files + dirs)
        self.paths_by_lower = {p.lower(): p for p in self.paths}

    def _find(self, top, extension):
        return sorted(p for p in self.paths if p.startswith(top + "/") and p.endswith(extension))

    def read(self, file):
        with open(os.path.join(self.res, file), encoding="utf-8") as f:
            return f.read()

    def _load_json(self, file):
        def to_dict(pairs):
            keys = [k for k, _ in pairs]
            self.duplicate_keys.extend((file, k) for k in sorted(set(keys)) if keys.count(k) > 1)
            return dict(pairs)

        def reject(constant):
            raise ValueError("%s isn't valid JSON" % constant)

        try:
            return json.loads(self.read(file), object_pairs_hook=to_dict, parse_constant=reject)
        except json.JSONDecodeError as e:
            self.syntax_errors.append((file, "invalid JSON at line %d, column %d: %s" % (e.lineno, e.colno, e.msg)))
        except (OSError, ValueError) as e:
            self.syntax_errors.append((file, "invalid JSON: %s" % e))
        return None

    def _load_map(self, file):
        try:
            return GameMap(ElementTree.fromstring(self.read(file).encode("utf-8")))
        except (OSError, ValueError, ElementTree.ParseError) as e:
            self.syntax_errors.append((file, "invalid XML: %s" % e))
            return None

    def _load_quests_list(self):
        try:
            lines = self.read("Data/gameplay/quests_list.txt").splitlines()
        except (OSError, ValueError):
            self.syntax_errors.append(("Data/gameplay/quests_list.txt", "can't be read"))
            return []
        return [os.path.normpath(line.strip()).replace(os.sep, "/") for line in lines if line.strip()]

    def _load_map_aliases(self):
        aliases = {}
        try:
            lines = self.read("Map/map_aliases.ini").splitlines()
        except (OSError, ValueError):
            self.syntax_errors.append(("Map/map_aliases.ini", "can't be read"))
            return {}
        for number, line in enumerate(lines, 1):
            line = line.strip()
            if not line or (line[0] == "[" and line[-1] == "]"):
                continue
            key, equals, value = line.partition("=")
            if not equals or not value.strip():
                self.syntax_errors.append(("Map/map_aliases.ini", "line %d: expected <alias> = <map>" % number))
            else:
                aliases.setdefault(key.strip(), value.strip())
        return aliases

    # Collecting

    def walk_json(self):
        """Yields (file, where, key, string) for every string value.
        `key` is the nearest object key above it."""
        for file, root in self.jsons.items():
            stack = [("", "", root)]
            while stack:
                where, key, value = stack.pop()
                if isinstance(value, dict):
                    stack += reversed([(where + "." + k if where else k, k, v) for k, v in value.items()])
                elif isinstance(value, list):
                    stack += reversed([("%s[%d]" % (where, i), key, v) for i, v in enumerate(value)])
                elif isinstance(value, str):
                    yield file, where, key, value

    def walk_maps(self):
        """Yields (file, where, property name, value) for every property of every map."""
        for file, game_map in self.maps.items():
            for name, value in game_map.properties.items():
                yield file, "map", name, value
            for layer, objects in game_map.layers.items():
                for i, properties in enumerate(objects):
                    for name, value in properties.items():
                        yield file, "%s %d" % (layer, i), name, value

    def _collect(self):
        for file, where, key, value in self.walk_json():
            if COMMAND_KEYS.search(key):
                # The game runs each string of an array as it is, without splitting it.
                self._add_command(file, where, value)
            elif CONDITION_KEYS.search(key):
                self.conditions.append((file, where, value))
        for file, where, name, value in self.walk_maps():
            if COMMAND_KEYS.search(name):
                for cmd in split_cmds(value):
                    self._add_command(file, where, cmd)
            elif CONDITION_KEYS.search(name):
                self.conditions.append((file, where, value))

    def _add_command(self, file, where, raw):
        if raw.count('"') % 2:
            self.unbalanced.append((file, where, raw))
        args = parse_args(raw)
        if not args:
            return
        command = Command(file, where, args, raw)
        self.commands.append(command)
        spec = self.source.commands.get(command.name)
        for i, arg in enumerate(args[1:]):
            param = spec.param(i) if spec else ""
            if re.search(r"^(cmds?|commands?)$", param, re.I):
                self._add_command(file, where, arg)
            elif param == "condition":
                self.conditions.append((file, where, " ".join(args[1 + i:])))
                break

    def can_open(self, file, portal_id):
        """Whether this door isn't locked, or some key fits it."""
        if self.maps[file].layers["Portal"][portal_id].get("isLocked") != "true":
            return True
        return any(isinstance(item, dict) and item.get("targetTmxMapFilePath") == file
                   and item.get("targetPortalId") == portal_id for item in self.jsons.values())

    def _find_reachable_maps(self):
        """Maps that the player can get to. Errors in the other ones are less urgent."""
        todo = [self.source.initial_map] + list(self.aliases.values())
        reachable = set()
        while todo:
            file = todo.pop()
            if file in reachable or file not in self.maps:
                continue
            reachable.add(file)
            todo += [p.get("destMap") for i, p in enumerate(self.maps[file].layers.get("Portal", []))
                     if self.can_open(file, i)]
        return reachable

    def is_legacy(self, file):
        file = file[len("Resources/"):] if file.startswith("Resources/") else file
        return (any(file.startswith(e) if e.endswith("/") else file == e for e in LEGACY_FILES)
                or (file in self.maps and file not in self.reachable_maps))

    def dialogues(self):
        return {f: j for f, j in self.jsons.items() if f.startswith("Data/dialogue/") and isinstance(j, dict)}


class GameMap:
    """The properties of a tmx map and of the objects in its object layers."""

    def __init__(self, root):
        self.properties = self._properties_of(root)
        self.layers = {}  # {layer: [properties of each object]}
        for group in root.iter("objectgroup"):
            # Like the game, use the first layer that has this name.
            self.layers.setdefault(group.get("name") or "", [self._properties_of(o) for o in group.findall("object")])
        self.images = [i.get("source") for i in root.iter("image") if i.get("source")]
        self.tilesets = [t.get("source") for t in root.iter("tileset") if t.get("source")]

    @staticmethod
    def _properties_of(element):
        # Values with more than one line are kept as the text of the element.
        return {p.get("name"): p.text or p.get("value") or "" for p in element.findall("properties/property")}


# --------------------------------------------------------------------------
# Dialogue trees
# --------------------------------------------------------------------------

NPC, PLAYER = "npc", "player"
CHILDREN_KEYS = ("children", "childrenOnExecFail")


class DialogueNode:
    def __init__(self, json_node, where, speaker):
        self.json, self.where, self.speaker = json_node, where, speaker
        lines = json_node.get("lines")
        self.lines = [s for s in lines if isinstance(s, str)] if isinstance(lines, list) else []
        self.children = []  # [[DialogueNode]], one list per key

    @property
    def shown_lines(self):
        # The menu shows only the first line of what the player may say.
        return self.lines[:1] if self.speaker == PLAYER else self.lines


def build_dialogue(tree):
    """The NPC says the root's lines. After that the player and the NPC take turns.
    Returns (roots, nodes). The root's `greetings` aren't nodes, see check_greetings."""
    nodes = []

    def build(json_node, where, speaker):
        node = DialogueNode(json_node, where, speaker)
        nodes.append(node)
        other = PLAYER if speaker == NPC else NPC
        for key in CHILDREN_KEYS:
            siblings = json_node.get(key)
            if isinstance(siblings, list):
                node.children.append([build(c, "%s.%s[%d]" % (where, key, i), other)
                                      for i, c in enumerate(siblings) if isinstance(c, dict)])
        return node

    roots = [build(tree, "root", NPC)]
    return roots, nodes


def count_words(s):
    return len(s.split())


def longest_path(roots, nodes):
    """The most words one can read from a root to an end. Conditions are ignored."""
    by_name = {}
    for node in nodes:
        by_name.setdefault(node.json.get("nodeName"), node)

    def measure(node, visited):
        if id(node) in visited:
            return 0  # a loop made by childrenRef
        visited = visited | {id(node)}
        owner = by_name.get(node.json["childrenRef"]) if node.json.get("childrenRef") else node
        children = [c for siblings in (owner.children if owner else []) for c in siblings]
        return (sum(count_words(s) for s in node.shown_lines)
                + max((measure(c, visited) for c in children), default=0))

    return max(measure(root, frozenset()) for root in roots)


# --------------------------------------------------------------------------
# Checks
# --------------------------------------------------------------------------

def quote(s, limit=70):
    return '"%s"' % (s if len(s) <= limit else s[:limit - 3] + "...")


def res(file):
    return "Resources/" + file


def check_syntax(data, report):
    for file, message in data.syntax_errors:
        report.syntax_error(res(file), message)
    for file, key in data.duplicate_keys:
        report.warning(res(file), "the key '%s' is there twice in one object, the game uses the first one" % key)


def check_dialogue_structure(data, report):
    """What DialogueTree::import and DialogueListView need."""
    used = {value for _, _, _, value in data.walk_json()} | {a for c in data.commands for a in c.args}

    for file, tree in data.dialogues().items():
        name = res(file)
        if not isinstance(tree.get("isQuestDialogueTree"), bool):
            report.error(name, "isQuestDialogueTree is missing or isn't true/false (crashes)")
        if file not in used and not data.is_legacy(file):
            report.warning(name, "nothing uses this dialogue")

        _, nodes = build_dialogue(tree)
        names = [n.json["nodeName"] for n in nodes if "nodeName" in n.json]
        for repeated in sorted({n for n in names if names.count(n) > 1}):
            report.error(name, "nodeName '%s' is used by more than one node" % repeated)

        for node in nodes:
            for key in ("lines", "exec") + (() if "childrenRef" in node.json else ("children",)):
                if not isinstance(node.json.get(key), list):
                    report.error(name, "%s: '%s' is missing or isn't a list (crashes)" % (node.where, key))
            if "childrenRef" in node.json and node.json["childrenRef"] not in names:
                report.error(name, "%s: childrenRef '%s' doesn't exist" % (node.where, node.json["childrenRef"]))
            if "childrenRef" in node.json and any(node.json.get(k) for k in CHILDREN_KEYS):
                report.warning(name, "%s: has childrenRef, so its own children are ignored" % node.where)
            if node.speaker == PLAYER and not node.lines:
                report.error(name, "%s: the player's choice has no line (crashes)" % node.where)
            if node.speaker == PLAYER and len(node.lines) > 1:
                report.warning(name, "%s: only the first of the player's %d lines is shown"
                               % (node.where, len(node.lines)))
            if node.speaker == PLAYER:
                for siblings in node.children:
                    for i, sibling in enumerate(siblings[:-1]):
                        if not str(sibling.json.get("condition", "")).strip():
                            report.warning(name, "%s: always chosen, so the answers after it are never used"
                                           % sibling.where)
                            break


def check_greetings(data, report):
    """See DialogueTree::importGreetings. Their conditions are checked by check_flags."""
    for file, tree in data.dialogues().items():
        name = res(file)
        if "greetings" not in tree:
            continue
        greetings = tree["greetings"]
        if not isinstance(greetings, list):
            report.error(name, "greetings isn't a list (crashes)")
            continue
        for i, greeting in enumerate(greetings):
            where = "greetings[%d]" % i
            if not isinstance(greeting, dict):
                report.error(name, "%s: isn't an object (crashes)" % where)
                continue
            for key in sorted(set(greeting) - {"condition", "lines", "priority"}):
                report.error(name, "%s: the game doesn't read '%s'" % (where, key))
            lines = greeting.get("lines")
            if not isinstance(lines, list) or not lines or not all(isinstance(s, str) and s for s in lines):
                report.error(name, "%s: 'lines' has to be a list of texts (crashes)" % where)
            elif len(lines) > MAX_LINES_PER_NODE:
                report.text_rule(name, "%s: %d lines in a row (max %d)" % (where, len(lines), MAX_LINES_PER_NODE))
            if not isinstance(greeting.get("condition", ""), str):
                report.error(name, "%s: 'condition' has to be a text" % where)
            if type(greeting.get("priority", 0)) is not int:
                report.error(name, "%s: 'priority' has to be an integer" % where)


REPLY_KEYS = ("loved", "liked", "neutral", "disliked", "alreadyGiven")


def check_friendship(data, report):
    """See Source/gameplay/Friendship.cc. Whether the paths exist is checked by check_paths."""
    list_file = "Data/gameplay/villagers_list.txt"
    try:
        listed = [line.strip() for line in data.read(list_file).splitlines() if line.strip()]
    except (OSError, ValueError):
        report.error(res(list_file), "can't be read (crashes)")
        return

    for path in listed:
        if "friendship" not in (data.jsons.get(path) or {}):
            report.error(res(list_file), "%s doesn't exist or has no friendship block" % path)

    ids = set()
    for file, character in data.jsons.items():
        if not file.startswith("Data/character/") or not isinstance(character, dict) or "friendship" not in character:
            continue
        name, block = res(file), character["friendship"]
        if file not in listed:
            report.error(name, "has a friendship block, but it isn't in villagers_list.txt")
        for key in sorted(set(block) ^ {"id", "loves", "likes", "dislikes", "replies"}):
            report.error(name, "friendship.%s is %s" % (key, "unknown to the game" if key in block else "missing"))
        if not FLAG_NAME.match(str(block.get("id", ""))) or block.get("id") in ids:
            report.error(name, "friendship.id '%s' is invalid or used twice" % block.get("id"))
        ids.add(block.get("id"))

        gifts = [item for key in ("loves", "likes", "dislikes") for item in block.get(key, [])]
        for item in sorted({item for item in gifts if gifts.count(item) > 1}):
            report.error(name, "friendship: %s is there more than once" % item)
        for item in gifts:
            if not item.startswith("Data/item/") or "/key/" in item or (
                    (data.jsons.get(item) or {}).get("isFixed") or (data.jsons.get(item) or {}).get("isKeepsake")):
                report.error(name, "friendship: %s can't be given" % item)

        replies = block.get("replies", {})
        for key in sorted(set(replies) ^ set(REPLY_KEYS)):
            report.error(name, "friendship.replies.%s is %s"
                         % (key, "unknown to the game" if key in replies else "missing"))
        for key, lines in replies.items():
            if not isinstance(lines, list) or not lines:
                report.error(name, "friendship.replies.%s has no lines" % key)
            elif not all(line.startswith(character.get("name", "") + ": ") for line in lines):
                report.error(name, "friendship.replies.%s: every line starts with the name of the speaker" % key)


def check_recipes(data, report):
    """Data/gameplay/recipes.json. Whether the paths exist is checked by check_paths."""
    file = "Data/gameplay/recipes.json"
    name = res(file)
    recipes = (data.jsons.get(file) or {}).get("recipes")
    if not isinstance(recipes, list):
        report.error(name, "has no list of recipes")
        return

    flags = {c.args[1] for c in data.commands if c.name in ("setflag", "addflag") and len(c.args) > 1}
    ids = set()
    for i, recipe in enumerate(recipes):
        where = "recipes[%d]" % i
        for key, kind in (("id", str), ("result", str), ("amount", int), ("ingredients", dict), ("unlockFlag", str)):
            if type(recipe.get(key)) is not kind:
                report.error(name, "%s: '%s' has to be of type %s" % (where, key, kind.__name__))
        if recipe.get("id") in ids:
            report.error(name, "%s: the id '%s' is used twice" % (where, recipe.get("id")))
        ids.add(recipe.get("id"))
        if not recipe.get("ingredients"):
            report.error(name, "%s: needs no ingredients" % where)
        for item, amount in (recipe.get("ingredients") or {}).items():
            if type(amount) is not int or amount < 1:
                report.error(name, "%s: needs %s of %s" % (where, amount, item))
        if recipe.get("unlockFlag") and recipe["unlockFlag"] not in flags:
            report.error(name, "%s: nothing sets the flag '%s'" % (where, recipe["unlockFlag"]))


def check_text_length(data, report):
    """Dialogue lines, narration, titles, hints and replies: at most 12 words per string.
    Descriptions: at most 12 words per sentence. At most 3 lines in a row."""

    def check_line(file, where, text):
        words = count_words(text)
        if words > MAX_WORDS_PER_LINE:
            report.text_rule(res(file), "%s: %d words (max %d): %s" % (where, words, MAX_WORDS_PER_LINE, quote(text)))

    def check_sentences(file, where, text):
        for sentence in re.split(r"(?<=[.!?])\s+", text):
            check_line(file, where + " (one sentence)", sentence)

    def check_count(file, where, lines):
        if len(lines) > MAX_LINES_PER_NODE:
            report.text_rule(res(file), "%s: %d lines in a row (max %d)" % (where, len(lines), MAX_LINES_PER_NODE))

    for file, tree in data.dialogues().items():
        if data.is_legacy(file):
            continue
        for node in build_dialogue(tree)[1]:
            check_count(file, node.where, node.shown_lines)

    def visit(file, where, key, value):
        if data.is_legacy(file) or COMMAND_KEYS.search(key) or RESOURCE_PATH.match(value):
            return
        if LINE_KEYS.search(key):
            check_line(file, where, value)
        elif SENTENCE_KEYS.search(key):
            check_sentences(file, where, value)

    for file, where, key, value in data.walk_json():
        visit(file, where, key, value)
    for file, where, key, value in data.walk_maps():
        visit(file, where, key, value)

    for command in data.commands:
        if data.is_legacy(command.file):
            continue
        if command.name == "narrate":
            check_count(command.file, command.where + " narrate", command.args[1:])
        if command.name in ("narrate", "echo"):
            for text in command.args[1:]:
                check_line(command.file, "%s %s" % (command.where, command.name), text)


def check_text_summary(data, report):
    """Not findings: the numbers that the plan has targets for."""
    report.summary("", "%-58s %5s %8s %8s %8s" % ("dialogue", "nodes", "words", "longest", "max/line"))
    for file, tree in data.dialogues().items():
        roots, nodes = build_dialogue(tree)
        lines = [s for n in nodes for s in n.shown_lines]
        report.summary(res(file), "%-58s %5d %8d %8d %8d%s" % (
            res(file), len(nodes), sum(map(count_words, lines)), longest_path(roots, nodes),
            max(map(count_words, lines), default=0), "  (unused)" if data.is_legacy(file) else ""))

    narrated = defaultdict(list)
    for command in data.commands:
        if command.name == "narrate":
            narrated[command.file] += command.args[1:]
    report.summary("", "%-58s %5s %8s %8s %8s" % ("narration", "lines", "words", "", "max/line"))
    for file, lines in sorted(narrated.items()):
        report.summary(res(file), "%-58s %5d %8d %8s %8d%s" % (
            res(file), len(lines), sum(map(count_words, lines)), "", max(map(count_words, lines), default=0),
            "  (unused)" if data.is_legacy(file) else ""))


NUMBER_PARAMS = {"amount", "gold", "stageIdx", "delaySec", "volume", "hour", "minute", "second", "x", "y",
                 "fadeInSec", "fadeOutSec", "delta"}


def check_commands(data, report):
    known = data.source.commands
    if not known:
        report.error("Source/ui/console/CommandHandler.h", "no commands found, this script has to be updated")
        return
    for spec in known.values():
        if spec.usage is None:
            report.warning("Source/ui/console/CommandHandler.cc", "%s has no Usage string" % spec.name)

    for file, where, raw in data.unbalanced:
        report.error(res(file), "%s: odd number of quotes (a ';' inside a text ends the command): %s"
                     % (where, quote(raw)))

    for command in data.commands:
        name = res(command.file)
        spec = known.get(command.name)
        if not spec:
            report.error(name, "%s: unknown command '%s' in %s" % (command.where, command.name, quote(command.raw)))
            continue
        if spec.usage is None:
            continue

        args = command.args[1:]
        usage = "usage: %s %s" % (spec.name, spec.usage)
        if len(args) < spec.num_required:
            report.error(name, "%s: too few arguments in %s, %s" % (command.where, quote(command.raw), usage))
        elif len(args) > len(spec.params) and not spec.is_variadic:
            add = report.error if spec.rejects_extra_args else report.warning
            add(name, "%s: too many arguments in %s, %s" % (command.where, quote(command.raw), usage))

        for i, arg in enumerate(args):
            param = spec.param(i)
            if param in NUMBER_PARAMS and not re.match(r"^[-+]?\d*\.?\d+", arg):
                report.error(name, "%s: <%s> is not a number in %s" % (command.where, param, quote(command.raw)))
            elif param == "mapAlias" and arg not in data.aliases:
                report.error(name, "%s: unknown map alias '%s'" % (command.where, arg))
            elif param == "mapAlias":
                target = data.maps.get(data.aliases[arg])
                if target and not target.layers.get("Portal"):
                    report.error(name, "%s: %s has no portal to appear at (crashes)" % (command.where, arg))
        if command.name in ("setflag", "addflag") and len(args) == 2:
            if not FLAG_NAME.match(args[0]) or not INT.match(args[1]):
                report.error(name, "%s: invalid flag or value in %s" % (command.where, quote(command.raw)))


def check_paths(data, report):
    def check(file, where, key, path):
        name = res(file)
        actual = data.paths_by_lower.get(path.rstrip("/").lower())
        if actual is None:
            report.error(name, "%s: %s doesn't exist" % (where, path))
        elif actual != path.rstrip("/"):
            report.warning(name, "%s: %s is spelled %s on disk (fails where upper and lower case differ)"
                           % (where, path, actual))
        elif DIRECTORY_KEYS.search(key) and not os.path.isdir(os.path.join(data.res, actual)):
            report.error(name, "%s: %s isn't a directory" % (where, path))

    for file, where, key, value in data.walk_json():
        if RESOURCE_PATH.match(value) and not COMMAND_KEYS.search(key):
            check(file, where, key, value)

    # Keys can be paths too, e.g. in defaultInventory and droppedItems.
    def walk_keys(file, value):
        for k, v in value.items() if isinstance(value, dict) else enumerate(value) if isinstance(value, list) else ():
            if isinstance(k, str) and RESOURCE_PATH.match(k):
                check(file, "key", "", k)
            walk_keys(file, v)

    for file, root in data.jsons.items():
        walk_keys(file, root)

    for command in data.commands:
        for arg in command.args[1:]:
            # Arguments that are commands themselves are in data.commands too.
            if RESOURCE_PATH.match(arg):
                check(command.file, command.where + " " + command.name, "", arg)

    for file, where, key, value in data.walk_maps():
        if COMMAND_KEYS.search(key) or not RESOURCE_PATH.match(value):
            continue
        if not data.source.has_literal(key):
            report.warning(res(file), "%s: the game doesn't read the property '%s'" % (where, key))
            continue
        if key == "destMap":
            continue  # see check_maps
        for token in re.split(r"[\s,]+", value) if key == "items" else [value]:
            if RESOURCE_PATH.match(token):
                check(file, where + " " + key, key, token)

    for file, game_map in data.maps.items():
        for source in game_map.images + game_map.tilesets:
            check(file, "tileset or image", "", os.path.normpath(
                os.path.join(os.path.dirname(file), source)).replace(os.sep, "/"))

    for alias, path in data.aliases.items():
        check("Map/map_aliases.ini", alias, "", path)
    for path in data.quests:
        check("Data/gameplay/quests_list.txt", "quest", "", path)


def find_source_flags(source):
    """Flags that C++ code sets, reads or computes. Returns (exact names, prefixes, read names)."""
    names, prefixes, reads = set(), set(), set()
    flags_code = "\n".join(c for p, c in source.files.items() if os.path.basename(p).startswith("StoryFlags"))
    for literal in re.findall(r'"([a-z][a-z0-9_]*)"', flags_code):
        if literal in OPERATORS:
            continue
        (prefixes if literal.endswith("_") else names).add(literal)
    names |= set(re.findall(r'\b\w*[fF]lags(?:\(\))?\s*(?:->|\.)\s*(?:set|add)\(\s*"([a-z0-9_]+)"', source.text))
    names |= set(re.findall(r'"(?:setflag|addflag) ([a-z0-9_]+)', source.text))
    reads |= set(re.findall(r'\b\w*[fF]lags(?:\(\))?\s*(?:->|\.)\s*get\(\s*"([a-z0-9_]+)"', source.text))
    for condition in re.findall(r'(?:evaluate\(\s*"|"checkflag )([^"]+)"', source.text):
        reads |= set(parse_condition(condition)[0])
    return names, prefixes, reads


def check_flags(data, report):
    writes, reads = defaultdict(list), defaultdict(list)
    for command in data.commands:
        if command.name in ("setflag", "addflag") and len(command.args) > 1:
            writes[command.args[1]].append((command.file, command.where))
    for file, where, condition in data.conditions:
        names, error = parse_condition(condition)
        if error:
            report.error(res(file), "%s: malformed condition %s: %s" % (where, quote(condition), error))
        for name in names:
            reads[name].append((file, where))

    source_names, source_prefixes, source_reads = find_source_flags(data.source)
    # Where a computed flag would be implemented. GameState.cc has the same words as save file keys.
    flags_code = "\n".join(code for path, code in data.source.files.items()
                           if "StoryFlags" in code and os.path.basename(path) != "GameState.cc")
    friendship_ids = {character["friendship"].get("id") for file, character in data.jsons.items()
                      if file.startswith("Data/character/") and isinstance(character, dict) and "friendship" in character}
    daily_keys = {c.args[1] for c in data.commands if c.name == "markdaily" and len(c.args) > 1}
    source_reads |= {recipe.get("unlockFlag") for recipe in
                     (data.jsons.get("Data/gameplay/recipes.json") or {}).get("recipes", [])}

    for name, places in sorted(reads.items()):
        file, where = next((p for p in places if not data.is_legacy(p[0])), places[0])
        prefix = next((p for p in source_prefixes | set(VIRTUAL_FLAG_PREFIXES) if name.startswith(p)), None)
        if prefix or name in source_names or name in VIRTUAL_FLAGS:
            if name not in source_names and prefix not in source_prefixes and '"%s"' % (prefix or name) not in flags_code:
                report.warning(res(file), "%s: '%s' is listed as computed by the game, but the code doesn't have it yet"
                               % (where, name))
            if prefix == "hearts_" and name[len(prefix):] not in friendship_ids:
                report.error(res(file), "%s: '%s' doesn't match any friendship id" % (where, name))
            if prefix == "today_" and name[len(prefix):] not in daily_keys:
                report.error(res(file), "%s: '%s' is read but there's no `markdaily %s`" % (where, name, name[len(prefix):]))
        elif name not in writes:
            report.error(res(file), "%s: the flag '%s' is read but nothing sets it (%d places)"
                         % (where, name, len(places)))

    for key in sorted(daily_keys - {name[len("today_"):] for name in reads if name.startswith("today_")}):
        command = next(c for c in data.commands if c.name == "markdaily" and c.args[1:] == [key])
        report.warning(res(command.file), "%s: nothing reads 'today_%s'" % (command.where, key))

    for name, places in sorted(writes.items()):
        if name in VIRTUAL_FLAGS or name.startswith(tuple(VIRTUAL_FLAG_PREFIXES)):
            report.error(res(places[0][0]), "%s: '%s' is computed by the game, so it can't be set" % (places[0][1], name))
            continue
        if name not in reads and name not in source_reads:
            report.warning(res(places[0][0]), "%s: the flag '%s' is set but nothing reads it" % (places[0][1], name))


def check_maps(data, report):
    for file, game_map in data.maps.items():
        name = res(file)
        for layer, required in data.source.required_properties.items():
            for i, properties in enumerate(game_map.layers.get(layer, [])):
                for missing in sorted(required - set(properties)):
                    report.error(name, "%s %d: the property '%s' is missing (crashes)" % (layer, i, missing))

        for i, portal in enumerate(game_map.layers.get("Portal", [])):
            target, index = portal.get("destMap"), portal.get("destPortalID", "")
            if target is None:
                continue
            if not target:
                if data.can_open(file, i):
                    report.error(name, "Portal %d: leads nowhere, but it can be opened" % i)
                continue
            problem = None
            if target not in data.maps:
                problem = "destMap %s doesn't exist" % target
            else:
                count = len(data.maps[target].layers.get("Portal", []))
                if not INT.match(index) or not 0 <= int(index) < count:
                    problem = "destPortalID is '%s', but %s has %d portals" % (index, target, count)
            if problem and data.can_open(file, i):
                report.error(name, "Portal %d: %s (crashes)" % (i, problem))
            elif problem:
                report.warning(name, "Portal %d: %s (harmless while the door is locked and has no key)" % (i, problem))

        for i, npc in enumerate(game_map.layers.get("Npcs", [])):
            if "json" in npc and not npc["json"].startswith("Data/character/"):
                report.error(name, "Npcs %d: json %s isn't a character" % (i, quote(npc["json"])))
            routine = [npc[key] for key in ("routineBeginHour", "routineEndHour") if key in npc]
            if routine and (len(routine) != 2 or not all(INT.match(hour) and 0 <= int(hour) <= 24 for hour in routine)):
                report.error(name, "Npcs %d: needs both routineBeginHour and routineEndHour, from 0 to 24" % i)
            if "routineCondition" in npc and not routine:
                report.error(name, "Npcs %d: routineCondition without routine hours" % i)

        for i, chest in enumerate(game_map.layers.get("Chest", [])):
            # Chest::parseContent: one "<item> <amount>" per line.
            for line in filter(None, chest.get("items", "").split("\n")):
                tokens = [t for t in line.split(" ") if t]
                if len(tokens) != 2 or not tokens[0].startswith("Data/item/") or not re.match(r"^[1-9]\d*$", tokens[1]):
                    report.error(name, "Chest %d: expected '<item> <amount>' on each line, got %s" % (i, quote(line)))

    # A key has to fit an existing door.
    for file, item in data.jsons.items():
        if isinstance(item, dict) and item.get("targetTmxMapFilePath") in data.maps:
            count = len(data.maps[item["targetTmxMapFilePath"]].layers.get("Portal", []))
            index = item.get("targetPortalId")
            if not isinstance(index, int) or not 0 <= index < count:
                report.error(res(file), "targetPortalId is %s, but %s has %d portals"
                             % (index, item["targetTmxMapFilePath"], count))


def check_quests(data, report):
    for file, quest in data.jsons.items():
        if not file.startswith("Data/quest/"):
            continue
        name = res(file)
        if file not in data.quests:
            report.error(name, "not in quests_list.txt, so it can't be started")
        if not isinstance(quest, dict) or not isinstance(quest.get("stages"), list) or not quest["stages"]:
            report.error(name, "has no stages (crashes)")
            continue
        for key in ("title", "desc"):
            if not isinstance(quest.get(key), str):
                report.error(name, "'%s' is missing (crashes)" % key)
        for i, stage in enumerate(quest["stages"]):
            objective = stage.get("objective") if isinstance(stage, dict) else None
            if not isinstance(objective, dict) or not isinstance(stage.get("exec"), list) \
                    or not isinstance(objective.get("objectiveType"), int) or not isinstance(objective.get("desc"), str):
                report.error(name, "stages[%d]: needs objective.objectiveType, objective.desc and exec (crashes)" % i)

    started = set()
    for command in data.commands:
        spec = data.source.commands.get(command.name)
        if not spec or "quest" not in spec.params or len(command.args) < 2:
            continue
        path = command.args[1 + spec.params.index("quest")]
        name = res(command.file)
        if command.name == "startquest":
            started.add(path)
        if path not in data.quests:
            report.error(name, "%s: %s isn't in quests_list.txt" % (command.where, path))
            continue
        quest = data.jsons.get(path)
        if command.name == "setstage" and len(command.args) > 2 and isinstance(quest, dict):
            count = len(quest.get("stages", []))
            stage = command.args[2]
            # Setting the stage after the last one completes the quest.
            if not INT.match(stage) or not 0 <= int(stage) <= count:
                report.error(name, "%s: stage %s of %s, which has %d stages (%d completes it)"
                             % (command.where, stage, path, count, count))
    for path in data.quests:
        if path not in started and path in data.jsons and path not in data.source.text:
            report.warning(res(path), "nothing starts this quest")


def png_size(path):
    with open(path, "rb") as f:
        header = f.read(24)
    if header[:8] != b"\x89PNG\r\n\x1a\n" or len(header) < 24:
        return None
    return int.from_bytes(header[16:20], "big"), int.from_bytes(header[20:24], "big")


def check_furniture(data, report):
    """See Source/item/Furniture.cc."""
    required = {"textureResDirPath": str, "itemType": int, "name": str, "desc": str, "price": int,
                "placement": str, "isFixed": bool, "interactCmds": list, "interactHint": str}
    furniture_type = 3  # Item::Type::FURNITURE

    for file, item in data.jsons.items():
        # The game picks the class of an item by this word in its path.
        is_furniture = file.startswith("Data/item/") and "furniture" in file
        if not isinstance(item, dict) or not file.startswith("Data/item/"):
            continue
        name = res(file)
        if is_furniture != (item.get("itemType") == furniture_type):
            report.error(name, "itemType %d and a path with 'furniture' in it belong together" % furniture_type)
        if type(item.get("isKeepsake", False)) is not bool:  # any item can have it, see Source/item/Item.cc
            report.error(name, "'isKeepsake' has to be of type bool (ignored)")
        if not is_furniture:
            continue

        for key, kind in required.items():
            if type(item.get(key)) is not kind:
                report.error(name, "'%s' has to be of type %s (crashes)" % (key, kind.__name__))
        if item.get("placement") not in ("floor", "wall"):
            report.error(name, "placement has to be 'floor' or 'wall', not %s" % quote(str(item.get("placement"))))
        if item.get("interactCmds") and not item.get("interactHint"):
            report.warning(name, "has interactCmds but no interactHint")
        for image, size in (("icon.png", (16, 16)), ("sprite.png", None)):
            path = "%s/%s" % (item.get("textureResDirPath"), image)
            full_path = os.path.join(data.res, path)
            if not os.path.isfile(full_path):
                report.error(name, "%s doesn't exist (crashes)" % path)
            elif not png_size(full_path):
                report.error(name, "%s isn't a PNG image" % path)
            elif size and png_size(full_path) != size:
                report.warning(name, "%s is %dx%d, not %dx%d" % ((path,) + png_size(full_path) + size))


def check_default_equipment(data, report):
    """What a character wears when it appears. Whether the files exist is checked by check_paths."""
    equipment_type = 0  # Item::Type::EQUIPMENT
    slots = 7  # Equipment::Type::SIZE

    for file, character in data.jsons.items():
        if not file.startswith("Data/character/") or not isinstance(character, dict):
            continue
        if "defaultEquipment" not in character:
            continue
        name = res(file)
        paths = character["defaultEquipment"]
        if not isinstance(paths, list) or not all(isinstance(path, str) for path in paths):
            report.error(name, "'defaultEquipment' has to be a list of item files")
            continue
        worn = {}
        for path in paths:
            # The game picks the class of an item by this directory in its path.
            if not path.startswith("Data/item/equipment/"):
                report.error(name, "defaultEquipment: %s isn't in Data/item/equipment/" % quote(path))
                continue
            item = data.jsons.get(path)
            if not isinstance(item, dict):
                continue
            slot = item.get("equipmentType")
            if item.get("itemType") != equipment_type or type(slot) is not int or not 0 <= slot < slots:
                report.error(name, "defaultEquipment: %s isn't an equipment" % path)
            elif slot in worn:
                report.error(name, "defaultEquipment: %s and %s need the same slot" % (worn[slot], path))
            else:
                worn[slot] = path


def check_paperdolls(data, report):
    """The layers of visible equipment, see Source/character/Paperdoll.cc. `tools/paperdoll.py verify` checks the pixels."""
    def check_size(layer, character):
        size = png_size(os.path.join(data.res, layer))
        expected = sheets.get(character)
        if not size:
            report.error(res(layer), "isn't a PNG image (not drawn)")
        elif expected and size != expected:
            report.error(res(layer), "is %dx%d, but the spritesheet of %s is %dx%d (not drawn)"
                         % (size + (character,) + expected))

    characters = {p.split("/")[2] for p in data.paths if re.fullmatch(r"Texture/character/[^/]+/spritesheet\.(png|plist)", p)}
    layers = defaultdict(list)
    for path in data._find("Texture/character", ".png"):
        match = re.fullmatch(r"Texture/character/([^/]+)/paperdoll/([^/]+)\.png", path)
        if match:
            layers[match[1]].append(path)

    sheets = {}
    for character, paths in sorted(layers.items()):
        folder = "Texture/character/" + character
        if folder + "/paperdoll/base.png" not in data.paths:
            report.error(res(folder + "/paperdoll"), "has layers but no base.png (never drawn)")
        for name in ("spritesheet.png", "spritesheet.plist"):
            if "%s/%s" % (folder, name) not in data.paths:
                report.error(res(folder), "has a paperdoll but no %s" % name)
        if folder + "/spritesheet.png" in data.paths:
            sheets[character] = png_size(os.path.join(data.res, folder, "spritesheet.png"))
        for path in paths:
            check_size(path, character)

    for path in data._find("Texture/item/equipment", ".png"):
        match = re.fullmatch(r"Texture/item/equipment/[^/]+/paperdoll/([^/]+)\.png", path)
        if not match:
            continue
        character = match[1]
        if character not in characters and character not in layers:
            character = re.sub(r"_back$", "", character)
        if character not in characters and character not in layers:
            report.error(res(path), "there is no character %s in Texture/character/ (never drawn)" % quote(character))
        elif "Texture/character/%s/paperdoll/base.png" % character not in data.paths:
            report.error(res(path), "%s has no paperdoll/base.png (never drawn)" % character)
        else:
            check_size(path, character)


def check_home(data, report):
    """See Source/gameplay/HomeDecor.cc. Whether the paths exist is checked by check_paths."""
    file = "Data/gameplay/home.json"
    home = data.jsons.get(file)
    if home is None:
        report.error(res(file), "doesn't exist or isn't valid (crashes)")
        return

    room = home["room"]
    if [room["ceiling"][0][0], room["ceiling"][-1][0]] != [room["minX"], room["maxX"]]:
        report.error(res(file), "the ceiling has to reach from minX to maxX")

    placed = set()
    for piece in home["startingPieces"]:
        item = data.jsons.get(piece["item"])
        placed.add(piece["item"])
        if "furniture" not in piece["item"]:
            report.error(res(file), "%s isn't a piece of furniture (crashes)" % piece["item"])
        elif item and item.get("placement") != "floor":
            report.error(res(file), "%s doesn't stand on the floor" % piece["item"])
        if not room["minX"] <= piece["x"] <= room["maxX"]:
            report.error(res(file), "%s is outside of the room" % piece["item"])
    for item_file, item in data.jsons.items():
        if (item_file.startswith("Data/item/furniture/") and isinstance(item, dict)
                and item.get("isFixed") and item_file not in placed):
            report.error(res(file), "%s is fixed, so it has to be one of the startingPieces" % item_file)


def check_gender(data, report):
    """Hints only. Every one of them has to be read by a person."""

    def speaker_of(file):
        stem = os.path.basename(file)
        return next((SPEAKERS[p] for p in sorted(SPEAKERS, key=len, reverse=True) if stem.startswith(p)), None)

    def check(file, where, text, speaker, listener):
        for pattern, reason in ((SELF_REFERENCES.get(speaker), "said by a %s" % speaker),
                                (FORMS_OF_ADDRESS.get(listener), "said to someone whose gender is '%s'" % listener)):
            match = pattern.search(text) if pattern else None
            if match:
                report.warning(res(file), "%s: '%s' %s: %s" % (where, match.group(0), reason, quote(text)))
        match = GENDERED_WORDS.search(text) if GENDERLESS_NAMES.search(text) else None
        if match:
            report.warning(res(file), "%s: '%s' in a line about the merchant: %s" % (where, match.group(0), quote(text)))

    for file, tree in data.dialogues().items():
        if data.is_legacy(file):
            continue
        npc = speaker_of(file)
        for node in build_dialogue(tree)[1]:
            speaker, listener = (npc, MAN) if node.speaker == NPC else (MAN, npc)
            for line in node.lines:
                check(file, node.where, line, speaker, listener)
        for i, greeting in enumerate(tree.get("greetings", [])):
            for line in greeting.get("lines", []):
                check(file, "greetings[%d]" % i, line, npc, MAN)
    for file, character in data.jsons.items():
        if file.startswith("Data/character/") and isinstance(character, dict):
            for key, lines in character.get("friendship", {}).get("replies", {}).items():
                for line in lines:
                    check(file, "friendship.replies.%s" % key, line, speaker_of(file), MAN)
    for command in data.commands:
        if command.name == "narrate" and not data.is_legacy(command.file):
            for text in command.args[1:]:
                name = text.partition(":")[0].lower() if ":" in text else ""
                check(command.file, command.where + " narrate", text, SPEAKERS.get(name), None)


def check_old_names(data, report):
    files = [p for p in data.paths if p.startswith("Data/") and p.endswith((".json", ".txt"))] + list(data.maps)
    for file in sorted(files):
        try:
            lines = data.read(file).splitlines()
        except (OSError, ValueError):
            continue
        for number, line in enumerate(lines, 1):
            for old, new in OLD_NAMES.items():
                if old in line:
                    report.warning(res(file), "line %d: old name '%s', now '%s'" % (number, old, new))


CHECKS = [
    ("Syntax", check_syntax),
    ("Dialogue structure", check_dialogue_structure),
    ("Greetings", check_greetings),
    ("Friendship", check_friendship),
    ("Recipes", check_recipes),
    ("Commands", check_commands),
    ("Paths", check_paths),
    ("Flags", check_flags),
    ("Maps", check_maps),
    ("Quests", check_quests),
    ("Furniture", check_furniture),
    ("Default equipment", check_default_equipment),
    ("Paperdolls", check_paperdolls),
    ("Home", check_home),
    ("Old names", check_old_names),
    ("Gender hints", check_gender),
    ("Text length", check_text_length),
    ("Text per file", check_text_summary),
]


def main():
    default_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description="Checks the game data under Resources/.")
    parser.add_argument("--strict", action="store_true", help="text that is too long is an error")
    parser.add_argument("--quiet", action="store_true", help="print errors and the final count only")
    parser.add_argument("--unused", action="store_true", help="also show what is wrong in unused files")
    parser.add_argument("--root", default=default_root, help="a tree that holds Source/ and Resources/")
    parser.add_argument("paths", nargs="*", help="only report findings in these files or directories")
    options = parser.parse_args()

    root = os.path.realpath(options.root)
    if not os.path.isdir(os.path.join(root, "Resources")):
        parser.error("no Resources/ in %s" % root)

    only_paths = []
    for path in options.paths:
        candidates = [os.path.realpath(p) for p in (path, os.path.join(root, path), os.path.join(root, "Resources", path))]
        found = next((p for p in candidates if os.path.exists(p) and (p + os.sep).startswith(root + os.sep)), None)
        if not found:
            parser.error("no such file or directory in the repo: %s" % path)
        if found != root:
            only_paths.append(os.path.relpath(found, root).replace(os.sep, "/"))

    data = Data(root)
    report = Report(options.strict, options.unused, only_paths)
    report.is_legacy = data.is_legacy
    for section, check in CHECKS:
        report.section = section
        check(data, report)
    return report.finish(options.quiet)


if __name__ == "__main__":
    sys.exit(main())
