"""Mutations of game/mp_text_ids.cpp against the original (core/core_diff.cpp): 9, 2 not building, 5 of 7 killed.

The ones left:
- array sizes: 8, 10 num.

Run: MUT_HARNESS=core MUT_BAT=build_core_diff.bat MUT_WRAPPER=part_mp_text_ids.cpp, then mutrun.py.
"""
import os

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..\\..\\..\\..'))
T = os.path.join(ROOT, 'src/game/mp_text_ids.cpp')

MUTATIONS = [
    (T, 'T 8 del', 'const int VOICE_CODEC_TEXTS[8] = {0xB40, 0xB41, 0xB42, 0xB43, 0xB44, 0xB45, 0xB46, 0xB47};\r\n', ';\r\n'),
    (T, 'T 8 num', 'const int VOICE_CODEC_TEXTS[8] = {0xB40, 0xB41, 0xB42, 0xB43, 0xB44, 0xB45, 0xB46, 0xB47};\r\n', 'const int VOICE_CODEC_TEXTS[9] = {0xB40, 0xB41, 0xB42, 0xB43, 0xB44, 0xB45, 0xB46, 0xB47};\r\n'),
    (T, 'T 10 del', 'const int GAME_TYPE_TEXTS[5] = {0xB4A, 0xB4B, 0xB4C, 0xB4D, 0x4E21};\r\n', ';\r\n'),
    (T, 'T 10 num', 'const int GAME_TYPE_TEXTS[5] = {0xB4A, 0xB4B, 0xB4C, 0xB4D, 0x4E21};\r\n', 'const int GAME_TYPE_TEXTS[6] = {0xB4A, 0xB4B, 0xB4C, 0xB4D, 0x4E21};\r\n'),
    (T, 'T 17 cmp', '    return codec >= 0 && codec < 8 ? VOICE_CODEC_TEXTS[codec] : VOICE_CODEC_OTHER;\r\n', '    return codec > 0 && codec < 8 ? VOICE_CODEC_TEXTS[codec] : VOICE_CODEC_OTHER;\r\n'),
    (T, 'T 17 num', '    return codec >= 0 && codec < 8 ? VOICE_CODEC_TEXTS[codec] : VOICE_CODEC_OTHER;\r\n', '    return codec >= 1 && codec < 8 ? VOICE_CODEC_TEXTS[codec] : VOICE_CODEC_OTHER;\r\n'),
    (T, 'T 22 cmp', '    return gameType >= -1 && gameType < 4 ? GAME_TYPE_TEXTS[gameType + 1] : GAME_TYPE_OTHER;\r\n', '    return gameType > -1 && gameType < 4 ? GAME_TYPE_TEXTS[gameType + 1] : GAME_TYPE_OTHER;\r\n'),
    (T, 'T 22 num', '    return gameType >= -1 && gameType < 4 ? GAME_TYPE_TEXTS[gameType + 1] : GAME_TYPE_OTHER;\r\n', '    return gameType >= -2 && gameType < 4 ? GAME_TYPE_TEXTS[gameType + 1] : GAME_TYPE_OTHER;\r\n'),
    (T, 'T 22 arith', '    return gameType >= -1 && gameType < 4 ? GAME_TYPE_TEXTS[gameType + 1] : GAME_TYPE_OTHER;\r\n', '    return gameType >= -1 && gameType < 4 ? GAME_TYPE_TEXTS[gameType - 1] : GAME_TYPE_OTHER;\r\n'),
]
