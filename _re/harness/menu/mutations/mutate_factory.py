"""Mutations of game/control_factory.cpp against the original (menu/factory_diff.cpp): 20, 10 not building, all 10
others killed.
"""
import os

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..\\..\\..\\..'))
T = os.path.join(ROOT, 'src/game/control_factory.cpp')

MUTATIONS = [
    (T, 'T 18 num', '    case 2: return new C_Button(scene, id, parent);\r\n', '    case 3: return new C_Button(scene, id, parent);\r\n'),
    (T, 'T 19 num', "    case 3: return new C_EditBox(scene, id, parent);   // (0x1b's)\r\n", "    case 4: return new C_EditBox(scene, id, parent);   // (0x1b's)\r\n"),
    (T, 'T 20 num', '    case 4: return new C_PictureControl(scene, id, parent);\r\n', '    case 5: return new C_PictureControl(scene, id, parent);\r\n'),
    (T, 'T 21 num', '    case 5: return new C_ControlGroup(scene, id, parent);\r\n', '    case 6: return new C_ControlGroup(scene, id, parent);\r\n'),
    (T, 'T 22 num', '    case 6: return new C_ListItem(scene, id, parent);\r\n', '    case 7: return new C_ListItem(scene, id, parent);\r\n'),
    (T, 'T 23 num', '    case 7: return new C_Slider(scene, id, parent);\r\n', '    case 8: return new C_Slider(scene, id, parent);\r\n'),
    (T, 'T 24 num', '    case 8: return new C_ScrollBar(scene, id, parent);\r\n', '    case 9: return new C_ScrollBar(scene, id, parent);\r\n'),
    (T, 'T 25 num', '    case 9: return new C_CheckBox(scene, id, parent);\r\n', '    case 10: return new C_CheckBox(scene, id, parent);\r\n'),
    (T, 'T 66 del', '    I3D_frame *childFrame = frame->FindChildFrame(desc->name.c_str(), FIND_CONTROL_FRAME);\r\n', '    ;\r\n'),
    (T, 'T 67 neg', '    if (!childFrame)\r\n', '    if (childFrame)\r\n'),
    (T, 'T 68 bool', '        return false;   // "ERROR : cannot find frame : %s !!"\r\n', '        return true;   // "ERROR : cannot find frame : %s !!"\r\n'),
    (T, 'T 69 del', '    C_Control *control = MakeControl(desc->type, m_scene, desc->id, this);\r\n', '    ;\r\n'),
    (T, 'T 70 neg', '    if (!control)\r\n', '    if (control)\r\n'),
    (T, 'T 71 bool', '        return false;   // "ERROR : cannot create item : %d !!"\r\n', '        return true;   // "ERROR : cannot create item : %d !!"\r\n'),
    (T, 'T 73 neg', '    if (!control->Create(childFrame, root, desc)) {\r\n', '    if (control->Create(childFrame, root, desc)) {\r\n'),
    (T, 'T 74 del', '        delete control;\r\n', '        ;\r\n'),
    (T, 'T 75 bool', '        return true;\r\n', '        return false;\r\n'),
    (T, 'T 77 del', '    control->SetStrings(desc->strings);\r\n', '    ;\r\n'),
    (T, 'T 79 del', '    control->HandleMessages(const_cast<std::vector<S_ControlMessage> &>(desc->messages));\r\n', '    ;\r\n'),
    (T, 'T 80 del', '    m_children.push_back(control);\r\n', '    ;\r\n'),
]
