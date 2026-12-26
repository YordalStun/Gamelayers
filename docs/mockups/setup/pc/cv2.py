# all the render needs of it: the light pattern already has the right size
def resize(a, size): assert a.shape[:2] == tuple(size)[::-1]; return a
