# pyright: reportUndefinedVariable=false

import os, glob, re, shutil, configparser
from jinja2 import Environment, FileSystemLoader
from yaml import load, Loader

BOARDS_DIR = os.path.join('data', 'boards')
COMMON_DIR = os.path.join('data', 'common')
FONTS_DIR = os.path.join('data', 'fonts')
WEBUI_DIR = os.path.join('data', 'webui')
FS_DIR = os.path.join('data', 'fs')
# A machine's web UI overlay is flat; these go back into the www/ subfolders.
WEBUI_SUBDIRS = {'.css': 'css', '.js': 'js'}

def deep_merge(base, override):
    """Recursively merge override dict into base dict, with override taking precedence."""
    for key, value in override.items():
        if key in base and isinstance(base[key], dict) and isinstance(value, dict):
            deep_merge(base[key], value)
        else:
            base[key] = value

def load_config_overlay(config_path):
    """Load a yaml to merge over an already-resolved config; its extends is moot."""
    with open(config_path) as f:
        config = load(f, Loader=Loader)
    config.pop('extends', None)
    return config

def load_board_config(build_board, build_platform):
    """Load board yaml with fallback to platform default, then base, applying extends/inheritance."""
    # Try board-specific config first, then platform default, then base
    board_path = os.path.join(BOARDS_DIR, f'{build_board}.yaml')
    platform_path = os.path.join(BOARDS_DIR, f'{build_platform}.yaml')
    base_path = os.path.join(BOARDS_DIR, 'base.yaml')

    if os.path.exists(board_path):
        config_path = board_path
    elif os.path.exists(platform_path):
        config_path = platform_path
    else:
        config_path = base_path

    with open(config_path) as f:
        config = load(f, Loader=Loader)

    # Apply extends/inheritance if present
    while 'extends' in config:
        parent_name = config.pop('extends')
        parent_path = os.path.join(BOARDS_DIR, f'{parent_name}.yaml')
        with open(parent_path) as f:
            parent = load(f, Loader=Loader)
        deep_merge(parent, config)
        config = parent

    return config

def install(src, dest_rel, template_name):
    """Copy src to dest_rel in the image, rendering it with jinja2 if it is a *.tmpl.* file."""
    destination = os.path.join(build_data_dir, dest_rel)
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    if not template_matcher.search(src):
        shutil.copy(src, destination)
        return
    print(f"processing template file {src}")
    # jinja2 insists on '/' as the path separator even on windows. see https://github.com/pallets/jinja/issues/767
    template = template_env.get_template(template_name.replace('\\', '/'))
    folder, name = os.path.split(destination)
    with open(os.path.join(folder, name.replace('.tmpl.', '.')), 'w') as f:
        f.write(template.render(config))

def install_tree(src_dir, dest_dir, loader_dir, skip=()):
    """Install every file under src_dir at the same relative path under dest_dir."""
    for filename in glob.iglob(os.path.join(src_dir, '**'), recursive=True):
        rel = os.path.relpath(filename, src_dir)
        if os.path.isfile(filename) and rel.split(os.sep)[0] not in skip:
            install(filename, os.path.join(dest_dir, rel), os.path.relpath(filename, loader_dir))

# collect environment variables
build_board = os.environ.get("FUJINET_BUILD_BOARD")
build_platform = os.environ.get("FUJINET_BUILD_PLATFORM")
build_data_dir = os.environ.get("BUILD_DATA_DIR")
dev_mode = False

# PROJECT_CONFIG is set by pio when passed the -i param to choose a specific ini file, and also build.sh uses same variable name too for consistency
ini_file = os.environ.get("PROJECT_CONFIG")

try:
    Import("env")
    # print(env.Dump())
except NameError:
    print("Running build_webui.py outside the PlatformIO environment.")
    env = None

# Still default to the old name if the user is manually running this script
if ini_file is None:
    ini_file = 'platformio.ini'

if env is not None:
    if build_board is None:
        build_board = env["PIOENV"]
    # PROGRAM_ARGS is a list of args provided by pio with "-a" switch
    # dev overlays the board config rather than replacing it, to keep its tweaks
    if 'dev' in env["PROGRAM_ARGS"]:
        dev_mode = True

    # this is set by "pio" if it is running the build
    if env["PROJECT_CONFIG"] is not None:
        ini_file = env["PROJECT_CONFIG"]

    if build_platform is None:
        pio_config = configparser.ConfigParser()
        pio_config.read(ini_file)
        build_platform = pio_config['fujinet']['build_platform']

if build_data_dir is None:
    build_data_dir = os.path.join("data", build_platform)

print(f"Building webUI into {build_data_dir}")
print(f"  build_platform: {build_platform}")
print(f"  build_board: {build_board}")
print(f"  config file: {ini_file}")
print(f"  dev overlay: {dev_mode}")

template_env = Environment(loader=FileSystemLoader([COMMON_DIR, WEBUI_DIR, FS_DIR]))
config = load_board_config(build_board, build_platform)

if dev_mode:
    deep_merge(config, load_config_overlay(os.path.join(BOARDS_DIR, 'dev.yaml')))

# Auto-set fujinet_pc flag for PC builds (allows eliminating redundant board files)
if build_board.startswith('fujinet-pc-'):
    if 'tweaks' not in config:
        config['tweaks'] = {}
    config['tweaks']['fujinet_pc'] = True

if not build_platform.startswith('BUILD_'):
    raise Exception(f"build_platform does not match BUILD_*, aborting")

data_build_platform_path = build_data_dir
if (os.path.isdir(data_build_platform_path)):
    shutil.rmtree(data_build_platform_path)

template_matcher = re.compile(r'^.*\.tmpl\.[a-zA-Z0-9_]+$')

install_tree(COMMON_DIR, '', COMMON_DIR)
install_tree(FONTS_DIR, 'f', FONTS_DIR)
# A webui/ folder named for an fs/ folder is that machine's overlay, installed below.
install_tree(WEBUI_DIR, 'www', WEBUI_DIR, skip=set(os.listdir(FS_DIR)))

# Later files replace earlier ones of the same name.
for name in config.get('fs', []):
    install_tree(os.path.join(FS_DIR, name), '', FS_DIR)
    for filename in glob.glob(os.path.join(WEBUI_DIR, name, '*')):
        ext = os.path.splitext(filename.replace('.tmpl.', '.'))[1]
        dest = os.path.join('www', WEBUI_SUBDIRS.get(ext, ''), os.path.basename(filename))
        install(filename, dest, os.path.relpath(filename, WEBUI_DIR))
