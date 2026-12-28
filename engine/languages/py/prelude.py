# The part of the runtime that is written in Python. Runs once, before any script.


class EntityScript:
    """The script of an entity: a file has one class that extends this. Every function is optional; the engine
    calls those there are (start, update, stop, on_collision, ...). self.entity and self.world are there from
    the beginning, in __init__ too."""
    pass


# What a list of the engine has besides [], len, in and for. Lists count from 0 here.
class ListMethods:
    def append(self, value):
        self[len(self)] = value

    def extend(self, values):
        for value in list(values):
            self[len(self)] = value

    def insert(self, index, value):
        n = len(self)
        if index < 0:
            index = max(0, index + n)
        i = n
        while i > index:
            self[i] = self[i - 1]
            i -= 1
        self[min(index, n)] = value

    def pop(self, index=-1):
        n = len(self)
        if index < 0:
            index += n
        if index < 0 or index >= n:
            raise IndexError('pop index out of range')
        value = self[index]
        for i in range(index, n - 1):
            self[i] = self[i + 1]
        del self[n - 1]
        return value

    def index(self, value):
        return list(self).index(value)

    def remove(self, value):
        self.pop(list(self).index(value))

    def count(self, value):
        return list(self).count(value)

    def clear(self):
        for i in range(len(self) - 1, -1, -1):
            del self[i]

    def copy(self):
        return list(self)


# And a table with names
class DictMethods:
    def keys(self):
        return list(self)

    def values(self):
        return [self[key] for key in self]

    def items(self):
        return [(key, self[key]) for key in self]

    def get(self, key, default=None):
        return self[key] if key in self else default

    def pop(self, key, default=None):
        if key not in self:
            return default
        value = self[key]
        del self[key]
        return value

    def update(self, other):
        for key, value in other.items():
            self[key] = value

    def clear(self):
        for key in list(self):
            del self[key]

    def copy(self):
        table = Table()
        for key in self:
            table[key] = self[key]
        return table


def show(value, depth=0):
    if type(value) is not type(Lua):
        return repr(value)
    if value.__plain__ is None:
        return '<object of the engine>'
    if depth > 3:
        return '...'
    if value.__plain__:
        return '[' + ', '.join([show(x, depth + 1) for x in value]) + ']'
    return '{' + ', '.join([repr(key) + ': ' + show(value[key], depth + 1) for key in value]) + '}'


# ---------- Saved games ----------
#
# What the scripts hold, as JSON: a list of objects that refer to each other by number, so what they share is still shared.
# A value is itself (text, True, a number) or a list [kind, ...]. Classes and functions are written as the file and name they are
# found at; the ones that are not at the top of a file are left out. _view, _place, _find, _method, _make, _live: py_state.c.

_vectors = {}


class _Saver:
    def __init__(self, scripts):
        self.entities = {id(script[1]): script[0] for script in scripts}
        self.numbers = {}
        self.waiting = []

    # None: it cannot be saved. Else a list with the value
    def write(self, value):
        kind = type(value)
        if value is None or kind is bool or kind is int or kind is float or kind is str:
            return [value]
        if value is world:
            return [['w']]
        if id(value) in self.entities:
            return [['i', self.entities[id(value)]]]
        at = _view(value)
        if at is not None:
            return [['v', at[0], at[1]]]
        if kind.__name__ in _vectors and _vectors[kind.__name__] is kind:
            return [['x', kind.__name__, list(value)]]
        place = _place(value)
        if place is not None:
            return [['p', place[0], place[1]]]
        method = _method(value)
        if method is not None:
            of = self.write(method[0])
            return None if of is None else [['m', of[0], method[1]]]
        if id(value) not in self.numbers:
            known = kind is list or kind is dict or kind is tuple or kind is set or kind is bytes or _live(value)
            if not known:
                made_by = _place(kind)
                if made_by is None or made_by[0] == '':
                    return None
            self.numbers[id(value)] = len(self.waiting)
            self.waiting.append(value)
        return [['o', self.numbers[id(value)]]]

    def some(self, value):
        written = self.write(value)
        return None if written is None else written[0]

    def fields(self, value, lost):
        out = []
        for name, part in value.__dict__.items():
            if lost is not None and (name == 'entity' or name == 'world'):
                continue
            written = self.write(part)
            if written is not None:
                out.append([name, written[0]])
            elif lost is not None:
                lost.append(name)
        return out

    def describe(self, value):
        kind = type(value)
        if _live(value):
            return {'kind': 'engine', 'number': Lua.Content._keep_object(value)}
        if kind is dict:
            return {'kind': 'dict', 'data': [[self.some(k), self.some(v)] for k, v in value.items()]}
        if kind is bytes:
            return {'kind': 'bytes', 'data': [b for b in value]}
        if kind is list or kind is tuple or kind is set:
            return {'kind': kind.__name__, 'data': [self.some(x) for x in value]}
        return {'kind': 'object', 'made_by': list(_place(kind)), 'fields': self.fields(value, None)}


def _save(scripts):
    saver = _Saver(scripts)
    roots = []
    for entity, script, file in scripts:
        lost = []
        roots.append({'entity': entity, 'fields': saver.fields(script, lost), 'lost': lost})
    objects = []
    while len(objects) < len(saver.waiting):
        objects.append(saver.describe(saver.waiting[len(objects)]))
    return {'roots': roots, 'objects': objects}


class _Loader:
    def __init__(self, scripts, objects):
        self.entities = {script[0]: script[1] for script in scripts}
        self.objects = objects
        self.made = [None] * len(objects)
        self.done = [False] * len(objects)

    def read(self, value):
        if type(value) is not list:
            return value
        kind = value[0]
        if kind == 'o':
            return self.make(value[1])
        if kind == 'w':
            return world
        if kind == 'i':
            return self.entities.get(value[1])
        if kind == 'p':
            return _find(value[1], value[2])
        if kind == 'x':
            return _vectors[value[1]](*value[2])
        if kind == 'm':
            return getattr(self.read(value[1]), value[2], None)
        try:
            path = value[2].split('.')
            at = world.get(value[1], path[0])
            for part in path[1:]:
                at = at[int(part)] if part[0] in '0123456789' else getattr(at, part)
            return at
        except Exception:
            return None

    def make(self, i):
        if self.done[i]:
            return self.made[i]
        o = self.objects[i]
        kind = o['kind']
        value = None
        if kind == 'engine':
            value = Lua.Content._kept_object(o['number'])
        elif kind == 'list':
            value = []
        elif kind == 'dict':
            value = {}
        elif kind == 'set':
            value = set()
        elif kind == 'bytes':
            value = bytes(o['data'])
        elif kind == 'tuple':
            value = tuple([self.read(x) for x in o['data']])
        else:
            made_by = _find(o['made_by'][0], o['made_by'][1])
            if made_by is not None:
                value = _make(made_by)
        self.made[i] = value
        self.done[i] = True
        return value

    def fill(self):
        for i in range(len(self.objects)):
            self.make(i)
        for i in range(len(self.objects)):
            o = self.objects[i]
            if o['kind'] == 'object' and self.made[i] is not None:
                for name, value in o['fields']:
                    setattr(self.made[i], name, self.read(value))
            elif o['kind'] == 'list':
                self.made[i].extend([self.read(x) for x in o['data']])
        for i in range(len(self.objects)):         # these look at what is in them, which is there by now
            o = self.objects[i]
            if o['kind'] == 'dict':
                for key, value in o['data']:
                    self.made[i][self.read(key)] = self.read(value)
            elif o['kind'] == 'set':
                for value in o['data']:
                    self.made[i].add(self.read(value))


# Gives the lines to warn with
def _load(scripts, saved):
    loader = _Loader(scripts, saved['objects'])
    loader.fill()
    files = {script[0]: script[2] for script in scripts}
    warnings = []
    for root in saved['roots']:
        script = loader.entities.get(root['entity'])
        if script is None:
            continue
        names = [name for name, value in root['fields']]
        for name in [name for name, value in script.__dict__.items()]:
            if name != 'entity' and name != 'world' and name not in names and name not in root['lost']:
                delattr(script, name)
        for name, value in root['fields']:
            setattr(script, name, loader.read(value))
        gone = [name for name in root['lost'] if getattr(script, name, None) is None]
        if len(gone) > 0 and not hasattr(script, 'on_loaded'):
            warnings.append('Load: ' + files[root['entity']] + ': ' + ', '.join(gone[:4]) + ' cannot be saved (such as a function made inside another, or a class not at the top of its file). Give the script an on_loaded that sets it up again')
    return warnings
