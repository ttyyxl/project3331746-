"""F09: consume ordinary entries returned by check_dirents, never dot entries."""

def check_tree(active, edges, report):
    if report['errors']:
        return None
    dirs = {i for i,n in active.items() if n['type'] == 2}
    incoming = {i: 0 for i in active}
    graph = {i: [] for i in dirs}
    errors = report['errors']

    def fail(i, field, msg, **where):
        errors.append(dict(code='F09', inode=i, field=field, message=msg, **where))

    if 1 not in dirs:
        fail(1, 'root', 'root inode 1 must be an active directory')
    for parent in sorted(dirs):
        for name, child, slot in edges[parent]:
            if name in (b'.', b'..') or child not in active:
                raise ValueError('expected validated ordinary F08 edges')
            incoming[child] += 1
            graph[parent].append(child)
            if child == 1:
                fail(1, 'root_reference', 'ordinary entry points to root', parent_inode=parent, slot=slot)
            elif child in dirs and incoming[child] == 2:
                fail(child, 'multiple_parents', 'directory has multiple ordinary entries', parent_inode=parent, slot=slot)

    seen = set()
    todo = [1] if 1 in dirs else []
    while todo:
        i = todo.pop()
        if i not in seen:
            seen.add(i)
            todo.extend(graph.get(i, ()))
    for i in sorted(set(active) - seen - {1}):
        fail(i, 'unreachable', 'active inode unreachable from root')

    # Inspect all components, including cycles outside the root tree.
    color = {}
    for start in sorted(dirs):
        if start in color:
            continue
        color[start] = 1
        stack = [(start, iter(graph[start]))]
        while stack:
            i, children = stack[-1]
            child = next(children, None)
            if child is None:
                color[i] = 2
                stack.pop()
            elif child in dirs:
                if color.get(child) == 1:
                    fail(child, 'cycle', 'directory cycle', parent_inode=i)
                elif child not in color:
                    color[child] = 1
                    stack.append((child, iter(graph[child])))
    report['tree_summary'] = dict(active=len(active), reachable=len(seen), directories=len(dirs))
    report['checks_completed'].append('directory_reachability')
    if errors:
        report.update(status='INVALID', structural_ok=False)
    return incoming
