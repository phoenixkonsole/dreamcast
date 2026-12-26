#!/usr/bin/env python3
"""Table of all entity classes for the static build: gen_classes.py OUT HEADER..."""
import re
import sys

out, headers = sys.argv[1], sys.argv[2:]
names = sorted({n for h in headers
                for n in re.findall(r'extern "C"\s+(?:DECL_DLL\s+)?CDLLEntityClass (\w+)_DLLClass;',
                                    open(h, encoding='latin-1').read())}, key=lambda n: n + '_DLLClass')
with open(out, 'w') as f:
    f.write('// made by gen_classes.py\nclass CDLLEntityClass;\nextern "C" {\n')
    f.writelines(f'extern CDLLEntityClass {n}_DLLClass;\n' for n in names)
    f.write('}\nstruct SamClass { const char *name; void *symbol; };\n'
            'extern const SamClass samClasses[];\nextern const int samClassCount;\n'
            'const SamClass samClasses[] = {\n')
    f.writelines(f'    {{ "{n}_DLLClass", (void *)&{n}_DLLClass }},\n' for n in names)
    f.write(f'}};\nconst int samClassCount = {len(names)};\n')
