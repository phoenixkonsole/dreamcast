"""File system over the pk3 archives of Medal of Honor: Allied Assault, and
the text formats the converter needs from them (shaders, TIKI models)."""
import glob
import os
import re
import zipfile


class Files:
    """Later archives win, as in the engine. Names are case-insensitive.
    Voices and music lie beside the archives: their folder does not count, no two have the same name."""

    def __init__(self, folder):
        self.index, self.archives, self.loose = {}, [], {}
        paths = []
        for root, _, names in os.walk(folder):
            paths += [os.path.join(root, n) for n in names if n.lower().endswith('.pk3')]
            self.loose.update((n.lower(), os.path.join(root, n)) for n in names if n.lower().endswith(('.wav', '.mp3', '.mus')))
        if not paths:
            raise ValueError(f'no .pk3 archives below {folder}')
        for path in sorted(paths, key=lambda p: os.path.basename(p).lower()):
            archive = zipfile.ZipFile(path)
            self.archives.append(archive)
            for info in archive.infolist():
                if not info.is_dir():
                    self.index[clean(info.filename)] = (archive, info)

    def __contains__(self, name):
        return clean(name) in self.index or self.beside(name) is not None

    def beside(self, name):
        """the path of a sound outside of the archives"""
        name = clean(name)
        return self.loose.get(name.rsplit('/', 1)[-1]) if name.startswith(('sound/', 'music/')) and name not in self.index else None

    def read(self, name):
        path = self.beside(name)
        if path:
            with open(path, 'rb') as f:
                return f.read()
        archive, info = self.index[clean(name)]
        return archive.read(info)

    def text(self, name):
        return self.read(name).decode('latin1')

    def newest_first(self, suffix):
        """in the order of the engine: archive by archive, the last one first"""
        found = {}
        for archive in reversed(self.archives):
            for info in archive.infolist():
                if info.filename.lower().endswith(suffix):
                    found.setdefault(clean(info.filename))
        return list(found)

    def names(self, prefix, suffix=''):
        return sorted(n for n in self.index if n.startswith(prefix) and n.endswith(suffix))


def clean(name):
    return re.sub('/+', '/', name.replace('\\', '/').lower()).lstrip('/')


def tokens(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    for line in text.splitlines():
        line = line.split('//')[0] if '"' not in line else line
        # // also occurs inside paths ("static//tree.tik"): only a comment after a blank
        yield re.findall(r'"[^"]*"|[{}]|[^\s{}"]+', line)


class Shader:
    def __init__(self, name):
        self.name = name
        self.image = None
        self.mirror = None
        self.frames, self.rate = [], 0
        self.scale = 1.0
        self.alpha = 'opaque'     # opaque, test, blend, add, filter
        self.two_sided = False
        self.hidden = False
        self.sky = None
        self.vertex_light = False
        self.lightmap = False


def parse_shaders(files):
    shaders = {}
    for name in files.names('scripts/', '.shader'):
        text = re.sub(r'/\*.*?\*/', ' ', files.text(name), flags=re.S)
        depth, shader, stage, pending = 0, None, None, None
        for line in text.splitlines():
            line = re.sub(r'(^|\s)//.*', '', line)
            for part in re.findall(r'[{}]|[^{}]+', line):
                words = part.replace('"', ' ').split()
                if not words:
                    continue
                if words[0] == '{':
                    depth += 1
                    if depth == 1:
                        shader = Shader(pending or '')
                    elif depth == 2:
                        stage = {'map': None, 'blend': None, 'test': False}
                elif words[0] == '}':
                    depth = max(0, depth - 1)
                    if depth == 1 and stage:
                        finish_stage(shader, stage)
                        stage = None
                    elif depth == 0 and shader:
                        shader.image = shader.image or shader.mirror
                        shaders.setdefault(clean(shader.name), shader)
                        shader = None
                elif depth == 0:
                    pending = words[0]
                elif depth == 1:
                    outer(shader, [w.lower() for w in words])
                else:
                    inner(shader, stage, [w.lower() for w in words])
    return shaders


def outer(shader, words):
    key = words[0]
    if key == 'cull' and len(words) > 1 and words[1] in ('none', 'disable', 'twosided'):
        shader.two_sided = True
    elif key == 'surfaceparm' and len(words) > 1:
        if words[1] == 'nodraw':
            shader.hidden = True
        elif words[1] == 'sky':
            shader.sky = shader.sky or ''
    elif key == 'skyparms' and len(words) > 1:
        shader.sky = words[1]
    elif key == 'spritescale' and len(words) > 1:
        shader.scale = float(words[1])


def inner(shader, stage, words):
    key = words[0]
    if key in ('map', 'clampmap', 'clampmapx', 'clampmapy') and len(words) > 1:
        # nextbundle adds a second image to the stage: the first one counts
        if words[1] == '$lightmap':
            shader.lightmap = True
            stage['map'] = stage['map'] or '$lightmap'
        elif stage['map'] in (None, '$lightmap'):
            stage['map'] = words[1]
    elif key in ('animmap', 'animmaponce', 'animmapphase') and len(words) > 2 and not stage['map']:
        images = [w for w in words[2:] if not re.fullmatch(r'[-\d.]+', w)]
        stage['map'] = images[0] if images else None
        if not shader.image:
            shader.frames, shader.rate = images, float(words[1]) if re.fullmatch(r'[\d.]+', words[1]) else 10
    elif key == 'alphafunc':
        stage['test'] = True
    elif key == 'tcgen' and len(words) > 1 and words[1].startswith('environment'):
        stage['mirror'] = True
    elif key == 'blendfunc' and len(words) > 1:
        stage['blend'] = ' '.join(words[1:3])
    elif key == 'rgbgen' and len(words) > 1 and words[1] in ('vertex', 'exactvertex'):
        shader.vertex_light = True


BLENDS = {
    'add': 'add', 'gl_one gl_one': 'add', 'gl_src_alpha gl_one': 'add',
    'filter': 'filter', 'gl_dst_color gl_zero': 'filter', 'gl_zero gl_src_color': 'filter',
}


def finish_stage(shader, stage):
    image = stage['map']
    if not image or image.startswith(('$', '*')) or shader.image:
        return
    if stage.get('mirror') and not stage['blend']:
        shader.mirror = image       # a reflection below the picture proper
        return
    shader.image = image
    if shader.mirror:
        return
    if stage['test']:
        shader.alpha = 'test'
    elif stage['blend']:
        shader.alpha = BLENDS.get(stage['blend'], 'blend')


def parse_tik(files, name, depth=0):
    """scale, origin, surfaces {name: shader}, meshes [skd], idle animation"""
    result = {'scale': 1.0, 'origin': (0.0, 0.0, 0.0), 'surfaces': {}, 'meshes': [], 'idle': None}
    path, section, level = '', None, 0
    for line in files.text(name).splitlines():
        line = re.sub(r'(^|\s)//.*', '', line)
        words = re.findall(r'"[^"]*"|[{}]|[^\s{}"]+', line)
        words = [w.strip('"') for w in words]
        i = 0
        if '/*' in line:
            break           # the editor's description follows
        while i < len(words):
            word = words[i].lower()
            if word == '{':
                level += 1
            elif word == '}':
                level -= 1
            elif level == 0:
                section = word
            elif level == 1 and section == 'setup':
                rest = words[i + 1:]
                if word == 'scale':
                    result['scale'] = float(rest[0])
                elif word == 'path':
                    path = rest[0]
                elif word == 'origin' and len(rest) >= 3:
                    result['origin'] = tuple(float(v) for v in rest[:3])
                elif word == 'skelmodel':
                    result['meshes'].append(clean(f'{path}/{rest[0]}'))
                elif word == 'surface' and len(rest) >= 3 and rest[1].lower() == 'shader':
                    result['surfaces'][rest[0].lower()] = rest[2]
                break
            elif level == 1 and section == 'animations':
                if len(words) > i + 1 and (word == 'idle' or not result['idle']):
                    result['idle'] = clean(f'{path}/{words[i + 1]}')
                break
            i += 1
    return result
