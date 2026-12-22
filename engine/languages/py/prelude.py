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
