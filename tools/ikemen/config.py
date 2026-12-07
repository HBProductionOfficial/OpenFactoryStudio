import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASELINE = ROOT / 'data' / 'engines' / 'mugen' / 'syntax.xml'
OUTPUT = ROOT / 'data' / 'engines' / 'mugen' / 'syntax-ikemen.xml'

REPO = 'ikemen-engine/Ikemen-GO'
RELEASE_REF = 'v1.0.0'  # entries the development branch has and this release lacks get minver="ikemendev"
COMMIT_API = 'https://api.github.com/repos/' + REPO + '/commits/'
TARBALL = 'https://codeload.github.com/' + REPO + '/tar.gz/'
WIKI_RAW = 'https://raw.githubusercontent.com/wiki/' + REPO + '/'
WIKI_REFS = 'https://github.com/' + REPO + '.wiki.git/info/refs?service=git-upload-pack'
WIKI = 'https://github.com/' + REPO + '/wiki/'
HOSTS = {'api.github.com', 'codeload.github.com', 'raw.githubusercontent.com', 'github.com'}
TIMEOUT = 60
MAX_TARBALL = 100 << 20
MAX_TEXT = 8 << 20

SCN, SCC, TN, TC, CF = ('State-controllers-(new)', 'State-controllers-(changed)', 'Triggers-(new)',
                        'Triggers-(changed)', 'Character-features')
SF, BF = 'Stage-features', 'Background-features'
SP, LF, SB = 'Screenpack-features', 'Lifebar-features', 'Storyboard-features'
# The last three pages are only read for the spelling of names.
PAGES = [SCN, SCC, TN, TC, CF, SF, BF, SP, LF, SB, 'Miscellaneous-info', 'Lua', '3D-Model-features']
# Needed by name. The scanner reads every src/*.go file, for the helper functions.
GO_FILES = ['compiler.go', 'compiler_functions.go', 'char.go', 'fightscreen.go', 'anim.go',
            'stage.go', 'system.go', 'iniutils.go', 'motif.go', 'storyboard.go']
# The start-up script, which reads the [Options] and [StoryMode] sections of select.def.
SELECT_SCRIPT = 'external/script/main.lua'

MAX_NAMES = 64  # a {a..b} range with more numbers than this becomes a "*" wildcard
PLAYERS = 8  # p1. to p8. keys: two sides of up to four players (MaxSimul in system.go)
GENERIC = re.compile(r'(type|persistent|ignorehitpause|triggerall|trigger\d+)$')
# Keys a Go function reads in a way the scanner can't follow.
HAND_PATTERNS = {'varSetSub': ['var(<n>)', 'fvar(<n>)', 'sysvar(<n>)', 'sysfvar(<n>)']}
# Their case labels are the keys, each also with a "<name>." in front ("round1.bgmusic").
INI_READERS = ['parseMusicSection']
# Wiki sections of other controllers that also describe a controller's parameters.
DOC_ALSO = {'modifyexplod': ['explod'], 'nothitby': ['hitby'], 'projectile': ['hitdef', 'explod'],
            'reversaldef': ['hitdef'], 'selfstate': ['changestate'], 'angleadd': ['angledraw']}

# Names that may be M.U.G.E.N 1.1 too, left out of the overlay. "@Block" means that block's syntax.xml params.
UNSURE = [
    ('State>ReversalDef', '@State>HitDef', 'Ikemen GO reads every HitDef key, M.U.G.E.N 1.1 may too'),
    ('State>StateTypeSet', 'value', 'may be an undocumented M.U.G.E.N form'),
    ('State>VarSet State>VarAdd State>ParentVarSet State>ParentVarAdd', 'sysv sysfv sysvar sysfvar',
     'sys variables may be undocumented M.U.G.E.N'),
    ('State>ModifyExplod', 'interpolation', 'the source marks it as a possible leftover'),
    ('consts:const', 'data.volume velocity.runjump.y velocity.runjump.back.y',
     'not in the Elecbyte 1.1 docs, may be M.U.G.E.N'),
    ('consts:const', 'movement.down.gethit.offset.x movement.down.gethit.offset.y',
     'not in the Elecbyte docs nor the wiki'),
    ('Movement', 'down.gethit.offset', 'not in the Elecbyte docs nor the wiki'),
    ('BGDef', 'bgclearcolor', 'M.U.G.E.N screenpack BGDefs have it, its stages may too'),
]

# File kind, Go file, function, start and end line inside it, and how the sections are told apart:
# None for a switch on the name, a section name when that part reads one section only, or "helper()".
LOADERS = [
    ('def', 'char.go', 'Char.load', None, '// Load constants', None),
    ('cns', 'char.go', 'Char.load', '// Load constants', None, None),
    ('def', 'char.go', 'Char.loadFx', None, None, None),
    ('def', 'compiler.go', 'CharCompiler.Compile', None, '// Load the command file', None),
    ('cmd', 'compiler.go', 'CharCompiler.Compile', '// Load the command file', '// Parse commands', None),
    ('cmd', 'compiler.go', 'CharCompiler.Compile', '// Parse commands', '// Compile state files', 'command'),
    ('fx', 'fightscreen.go', 'loadFightFx', None, None, None),
    ('stage', 'stage.go', 'loadStage', None, 'bgcdef := *newBgCtrl()', 'getSection()'),
    ('stage', 'stage.go', 'loadStage', 'bgcdef := *newBgCtrl()', None, None),
    ('stage', 'system.go', 'Select.AddStage', None, None, None),
    ('fight', 'fightscreen.go', 'loadFightScreen', None, None, None),
]
# Files read into a Go struct by its `ini:"..."` tags: kind, Go type of the whole file, loader.
STRUCT_ROOTS = [('motif', 'Motif', 'loadMotif'), ('storyboard', 'Storyboard', 'loadStoryboard')]
# Sections the program accepts without a syntax.xml block (setBuiltInSections in MugenSyntax.cpp).
# A new block for one would turn the M.U.G.E.N keys of that section into errors, so they are left out.
BUILT_IN_SECTIONS = ['info', 'files', 'begin action', 'bgdef', 'bg', 'bgctrldef', 'bgctrl',
                     'characters', 'extrastages']
# Menus whose "<menu>.itemname.<item>" keys script.go reads, outside the struct.
ITEM_MENUS = ['menu', 'teammenu']
# Readers of sections with a type line ("[BG 1]" with "type = normal"): sections, Go file and function.
# Every section listed takes the same types; the first one is the one syntax.xml has.
TYPED_READERS = [('bg', 'stage.go', 'readBackGround'), ('bgctrl bgctrl3d', 'stage.go', 'bgCtrl.read')]
# The program reads AIR files with its own parser and has no editor for CommonFX .def files: no type for these.
KIND_TYPES = {'def': 'char', 'cns': 'state', 'cmd': 'command', 'stage': 'stage', 'fight': 'fight',
              'select': 'select', 'motif': 'motif', 'storyboard': 'storyboard', 'air': None, 'fx': None}
# Wiki pages that document each kind's sections: page, anchor prefix and heading level of the section headings.
KIND_DOCS = {'def': [(CF, 'def_', 2)], 'cns': [(CF, 'cns_', 2)], 'cmd': [(CF, 'cmd_', 2)],
             'stage': [(SF, '', 2), (BF, '', 2)], 'fight': [(LF, '', 2)], 'storyboard': [(SB, '', 1)]}
# The doc link of a kind whose wiki page has no heading per section.
KIND_PAGES = {'motif': (SP, 'parameters'), 'select': (SP, 'select')}
