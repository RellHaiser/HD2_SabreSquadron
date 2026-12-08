"""Mutations of game/video_text_box.cpp against the original (menu/text_box_diff.cpp): 33, 1 not building, 30 of 32
killed.

The ones left:
- exactly at the limit below the screen: 10 num, 35 cmp.
"""
import os

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..\\..\\..\\..'))
T = os.path.join(ROOT, 'src/game/video_text_box.cpp')

MUTATIONS = [
    (T, 'T 10 num', 'constexpr int BELOW_SCREEN = 100;\r\n', 'constexpr int BELOW_SCREEN = 101;\r\n'),
    (T, 'T 12 num', 'constexpr float WIDTH_UNIT = 1.0f / 1024.0f;\r\n', 'constexpr float WIDTH_UNIT = 1.5f / 1024.0f;\r\n'),
    (T, 'T 13 num', 'constexpr float FADE_HEIGHT = 100.0f;\r\n', 'constexpr float FADE_HEIGHT = 150.0f;\r\n'),
    (T, 'T 21 neg', '    if (!m_placed)\r\n', '    if (m_placed)\r\n'),
    (T, 'T 23 del', '    m_batching = m_fonts->IsBatching();\r\n', '    ;\r\n'),
    (T, 'T 25 del', '        Layout();\r\n', '        ;\r\n'),
    (T, 'T 26 del', '        m_firstLine = 0;\r\n', '        ;\r\n'),
    (T, 'T 26 num', '        m_firstLine = 0;\r\n', '        m_firstLine = 1;\r\n'),
    (T, 'T 28 cmp', '    for (unsigned index = m_firstLine; index < m_lines.size(); ++index) {\r\n', '    for (unsigned index = m_firstLine; index <= m_lines.size(); ++index) {\r\n'),
    (T, 'T 29 del', '        const S_TextLine *line = m_lines[index];\r\n', '        ;\r\n'),
    (T, 'T 30 del', '        m_penY = static_cast<int16_t>(line->y - m_scroll);\r\n', '        ;\r\n'),
    (T, 'T 30 arith', '        m_penY = static_cast<int16_t>(line->y - m_scroll);\r\n', '        m_penY = static_cast<int16_t>(line->y + m_scroll);\r\n'),
    (T, 'T 31 cmp', '        if (m_penY < 0) {\r\n', '        if (m_penY <= 0) {\r\n'),
    (T, 'T 31 num', '        if (m_penY < 0) {\r\n', '        if (m_penY < 1) {\r\n'),
    (T, 'T 32 del', '            m_firstLine = index + 1;\r\n', '            ;\r\n'),
    (T, 'T 32 num', '            m_firstLine = index + 1;\r\n', '            m_firstLine = index + 2;\r\n'),
    (T, 'T 32 arith', '            m_firstLine = index + 1;\r\n', '            m_firstLine = index - 1;\r\n'),
    (T, 'T 35 cmp', '        if (m_penY > m_screenHeight + BELOW_SCREEN)\r\n', '        if (m_penY >= m_screenHeight + BELOW_SCREEN)\r\n'),
    (T, 'T 35 arith', '        if (m_penY > m_screenHeight + BELOW_SCREEN)\r\n', '        if (m_penY > m_screenHeight - BELOW_SCREEN)\r\n'),
    (T, 'T 39 neg', '            if (!SelectStyle(word->style))\r\n', '            if (SelectStyle(word->style))\r\n'),
    (T, 'T 42 del', '            m_penX = word->x;\r\n', '            ;\r\n'),
    (T, 'T 43 del', '            DrawString(word->text, colour);\r\n', '            ;\r\n'),
    (T, 'T 47 arith', '    const int fade = static_cast<int>(static_cast<float>(m_screenWidth) * WIDTH_UNIT * FADE_HEIGHT);\r\n', '    const int fade = static_cast<int>(static_cast<float>(m_screenWidth) / WIDTH_UNIT * FADE_HEIGHT);\r\n'),
    (T, 'T 50 del', '    GetIGraph()->SetTexture(nullptr, 0);\r\n', '    ;\r\n'),
    (T, 'T 50 num', '    GetIGraph()->SetTexture(nullptr, 0);\r\n', '    GetIGraph()->SetTexture(nullptr, 1);\r\n'),
    (T, 'T 52 del', '    SetTextBoxQuad(0.0f, 0.0f, width, static_cast<float>(fade), BLACK, CLEAR);\r\n', '    ;\r\n'),
    (T, 'T 52 num', '    SetTextBoxQuad(0.0f, 0.0f, width, static_cast<float>(fade), BLACK, CLEAR);\r\n', '    SetTextBoxQuad(1.0f, 0.0f, width, static_cast<float>(fade), BLACK, CLEAR);\r\n'),
    (T, 'T 54 del', '    SetTextBoxQuad(0.0f, static_cast<float>(m_screenHeight - fade), width, height, CLEAR, BLACK);\r\n', '    ;\r\n'),
    (T, 'T 54 num', '    SetTextBoxQuad(0.0f, static_cast<float>(m_screenHeight - fade), width, height, CLEAR, BLACK);\r\n', '    SetTextBoxQuad(1.0f, static_cast<float>(m_screenHeight - fade), width, height, CLEAR, BLACK);\r\n'),
    (T, 'T 54 arith', '    SetTextBoxQuad(0.0f, static_cast<float>(m_screenHeight - fade), width, height, CLEAR, BLACK);\r\n', '    SetTextBoxQuad(0.0f, static_cast<float>(m_screenHeight + fade), width, height, CLEAR, BLACK);\r\n'),
    (T, 'T 60 del', '    m_scroll = pixels;\r\n', '    ;\r\n'),
    (T, 'T 61 bool', '    return true;\r\n', '    return false;\r\n'),
    (T, 'T 66 cmp', '    return m_firstLine >= m_lines.size();\r\n', '    return m_firstLine > m_lines.size();\r\n'),
]
