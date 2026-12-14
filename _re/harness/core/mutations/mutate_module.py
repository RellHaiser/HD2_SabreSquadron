"""Mutations of game/module.cpp against the original (core/core_diff.cpp): 22, 2 not building, 17 of 20 killed.

The ones left:
- past the table's end (zero there): 48 arith, 76, 101 cmp.

Run: MUT_HARNESS=core MUT_BAT=build_core_diff.bat MUT_WRAPPER=part_module.cpp, then mutrun.py.
"""
import os

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..\\..\\..\\..'))
T = os.path.join(ROOT, 'src/game/module.cpp')

MUTATIONS = [
    (T, 'T 5 del', 'C_Module *g_modules[MODULE_COUNT];                           // 0x0089bbe8\r\n', ';\r\n'),
    (T, 'T 15 del', '    g_modules[id] = this;\r\n', '    ;\r\n'),
    (T, 'T 20 del', '    g_modules[m_id] = nullptr;\r\n', '    ;\r\n'),
    (T, 'T 30 del', '            fn(*module);\r\n', '            ;\r\n'),
    (T, 'T 48 cmp', '    for (int i = MODULE_COUNT - 1; i >= 0; --i) {\r\n', '    for (int i = MODULE_COUNT - 1; i > 0; --i) {\r\n'),
    (T, 'T 48 num', '    for (int i = MODULE_COUNT - 1; i >= 0; --i) {\r\n', '    for (int i = MODULE_COUNT - 2; i >= 0; --i) {\r\n'),
    (T, 'T 48 arith', '    for (int i = MODULE_COUNT - 1; i >= 0; --i) {\r\n', '    for (int i = MODULE_COUNT + 1; i >= 0; --i) {\r\n'),
    (T, 'T 50 del', '            g_modules[i]->StopMission(server);\r\n', '            ;\r\n'),
    (T, 'T 61 bool', '    return g_modules[moduleId] ? g_modules[moduleId]->OnMessage(msg) : false;\r\n', '    return g_modules[moduleId] ? g_modules[moduleId]->OnMessage(msg) : true;\r\n'),
    (T, 'T 68 bool', '    return g_modules[moduleId] ? g_modules[moduleId]->Unknown28(msg) : false;\r\n', '    return g_modules[moduleId] ? g_modules[moduleId]->Unknown28(msg) : true;\r\n'),
    (T, 'T 73 neg', '    if (!chunk.IsOpen() || !chunk.Begin(CHUNK_MODULES))\r\n', '    if (chunk.IsOpen() || !chunk.Begin(CHUNK_MODULES))\r\n'),
    (T, 'T 76 cmp', '    for (int id = 0; id < MODULE_COUNT; ++id) {\r\n', '    for (int id = 0; id <= MODULE_COUNT; ++id) {\r\n'),
    (T, 'T 76 num', '    for (int id = 0; id < MODULE_COUNT; ++id) {\r\n', '    for (int id = 1; id < MODULE_COUNT; ++id) {\r\n'),
    (T, 'T 77 neg', '        if (!g_modules[id])\r\n', '        if (g_modules[id])\r\n'),
    (T, 'T 79 del', '        chunk.Begin(static_cast<uint16_t>(id));\r\n', '        ;\r\n'),
    (T, 'T 80 del', '        g_modules[id]->SaveGame(chunk);\r\n', '        ;\r\n'),
    (T, 'T 89 del', '    uint16_t id;\r\n', '    ;\r\n'),
    (T, 'T 90 neg', '    if (!chunk.Descend(id))\r\n', '    if (chunk.Descend(id))\r\n'),
    (T, 'T 92 cmp', '    if (id != CHUNK_MODULES) {\r\n', '    if (id == CHUNK_MODULES) {\r\n'),
    (T, 'T 100 del', '        chunk.Descend(moduleId);\r\n', '        ;\r\n'),
    (T, 'T 101 cmp', '        if (moduleId < MODULE_COUNT && g_modules[moduleId])\r\n', '        if (moduleId <= MODULE_COUNT && g_modules[moduleId])\r\n'),
    (T, 'T 102 del', '            g_modules[moduleId]->LoadGame(chunk);\r\n', '            ;\r\n'),
]
