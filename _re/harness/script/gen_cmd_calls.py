"""Writes cmd_calls.s and cmd_calls.inc for the game command test (cmd_diff.cpp, Script part 3).

cmd_calls.s: for every game function the port's interpreter calls that the test does not link (the link's undefined
references), a stub that enters the shared logger (CmdCallEntry: pushes the call's index and side, the logger decodes
the arguments, logs, answers and pops what the callee would); a variable's stub is 64 KB of zeros.
cmd_calls.inc: the calls' table (name, the original's address, how each side passes the arguments, the argument kinds,
the answer's kind) and the engine's virtual slots (src/ls3d/i3d.h: every I3DMETHOD with its offset), which both sides
call alike (__stdcall, `this` on the stack).

Run it when build_cmd.bat's link reports an undefined reference (the port's symbols changed): python gen_cmd_calls.py,
then build_cmd.bat. Script parts 6 and 7 (mod_diff.cpp, the script module): python gen_cmd_calls.py mod writes
mod_calls.s and mod_calls.inc from build_mod.bat's link. A function the table below does not know stops it: add it (the original's address from the port's
header comments or Ghidra, its calling convention there, the answer's kind).

Argument kinds: i int (and enums, unsigned), b bool (the low byte), f float, s a string (char *), p a pointer (logged
as the object it names), v a vector (S_vector &: 3 floats), m a matrix (S_matrix &: 16 floats), q a quaternion
(S_quat &), r a raw word, h an unsigned short (the low half), o a vector the callee fills (std::vector<unsigned short> *),
c a human command (S_HumanCommand &: its fields), . the rest of a variadic call; an S_vector by value is three f. Answers:
v none, i int, b bool, p pointer, f float (ST0)."""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MINGW = r"C:\nim-2.2.6\dist\mingw32\bin"
SRC = os.path.normpath(os.path.join(HERE, "..", "..", "..", "src"))

# The original's side of each call: address, calling convention ('thiscall', 'stdcall', 'cdecl', 'fastcall'; a member
# called through a vtable there: 'vt+0xNN' on the object), the answer's kind. None: the test provides the function
# itself (not logged).
ORIG = {
    'C_Car::IsCheckpointMarked(int) const': ("0x004dab20", "thiscall", "b"),
    'C_Car::GetFootprint(I3D_frame**, float*, float*) const': ("0x004dac00", "thiscall", "v"),
    'GetGEffects()': ("0x00486510", "stdcall", "p"),
    'SetFrameData(I3D_frame*, S_FrameData const&)': ("0x006e9ea0", "fastcall", "v"),   # (ECX the frame, EDX the data)
    'GetSoundModule()': ("0x004336c0", "stdcall", "p"),
    'EnableSpawnZone(char const*, int)': ("0x0069f320", "stdcall", "b"),
    # (A C_NetGame member there, its `this` unused: RET 4, the stdcall shape.)
    'CanPlayerRespawn(int)': ("0x00730970", "stdcall", "b"),
    'GetLightMapGroups()': ("0x0048cb00", "stdcall", "p"),
    'SetObjectiveStatus(int, int)': ("0x006b6830", "stdcall", "v"),
    'SendScriptNetMessage(C_BitStream*)': ("0x00424580", "fastcall", "v"),
    'BeginScriptNetMessage(int, bool)': ("0x00424540", "fastcall", "p"),
    'C_AirAttack::SetTarget(bool, I3D_frame*)': ("0x005e7570", "thiscall", "v"),
    'C_BitStream::WriteString(char const*)': ("0x0073d440", "thiscall", "v"),
    'C_BitStream::WriteBits(unsigned int, int)': ("0x0073d320", "thiscall", "v"),
    'C_Interface::SetTimer(int)': ("0x0049dde0", "thiscall", "v"),
    'C_ItemActor::TeleportTo(I3D_frame*)': ("0x005b7920", "thiscall", "v"),
    'C_Junkers88::SetState(int)': ("0x005f0a90", "thiscall", "v"),
    'C_SupplyBox::SetEnabled(bool)': ("0x005fa290", "thiscall", "v"),
    'S_Explosion::Execute()': ("0x006df540", "thiscall", "v"),
    'C_Debriefing::AddText(int)': ("0x006a6c10", "thiscall", "v"),
    'C_Decorators::SetOn(bool)': ("0x0047b010", "thiscall", "v"),
    # the application (ga_diff)
    'GetConsole()': ("0x0069f4b0", "cdecl", "p"),
    'ReadConsoleToken(char const**, char*, int*, char*)': ("0x007445d0", "fastcall", "i"),
    'ShowGameMenuMessage(int)': ("0x0069e9b0", "stdcall", "v"),
    'C_Campaign::CountMissions(int)': ("0x006b9350", "thiscall", "i"),
    'C_Campaign::PreviousScreen()': ("0x006b8e40", "thiscall", "p"),
    'C_Campaign::AdvanceToMission()': ("0x006b8d40", "thiscall", "b"),
    'C_Campaign::GetMissionNumber(int)': ("0x006b91e0", "thiscall", "i"),
    'C_Campaign::GetCurrentMission()': ("0x006b94b0", "thiscall", "p"),
    'C_Campaign::SetupMultiplayerMission()': ("0x006b8a20", "thiscall", "b"),
    'C_Campaign::NextStep()': ("0x006b8dc0", "thiscall", "p"),
    'C_Controls::GetValues(float**, bool)': ("0x006c7600", "thiscall", "i"),
    'C_MenuState::Start(void*)': ("", "thiscall", "b"),
    'C_MenuState::C_MenuState()': ("0x0067edd0", "thiscall", "p"),
    'C_MovieState::Play(char const*, int)': ("0x0066ede0", "thiscall", "b"),
    'C_GameProfile::SetLastSave(C_str const&)': ("0x006b79f0", "thiscall", "v"),
    'C_GameProfile::ResetSession()': ("0x006b7310", "thiscall", "v"),
    'C_GameProfile::LoadGameChunk(C_chunk&)': ("0x006b75d0", "thiscall", "b"),
    'C_GameProfile::LoadSavedGame(C_chunk&)': ("0x006b7730", "thiscall", "b"),
    'C_GameProfile::SaveGameChunk(C_chunk&)': ("0x006b74e0", "thiscall", "b"),
    'C_GameProfile::SelectLastPlayer()': ("0x006b6940", "thiscall", "v"),
    'C_GameProfile::Init()': ("0x006b68f0", "thiscall", "b"),
    'C_ConsoleState::ShowBanner()': ("0x007443a0", "thiscall", "v"),
    'C_ConsoleState::C_ConsoleState(char const*)': ("0x007442e0", "thiscall", "p"),
    'C_LoaderScreen::AddPlayer(char const*, int)': ("0x006ca920", "thiscall", "v"),
    'C_EquipmentMenu::C_EquipmentMenu()': ("", "thiscall", "p"),
    'C_PlayerProfile::ApplyVolume()': ("0x006b35c0", "thiscall", "v"),
    'C_ResourceCache<I3D_shadow>::Clear()': ("", "thiscall", "v"),
    'C_ResourceCache<I3D_animation_set>::Clear()': ("", "thiscall", "v"),
    'C_ResourceCache<I3D_model>::Clear()': ("", "thiscall", "v"),
    'C_ResourceCache<I3D_sound>::Clear()': ("", "thiscall", "v"),
    'C_game::EndMission(int)': ("0x0069a7d0", "thiscall", "v"),
    'C_game::OpenGameMenu(int)': ("0x0069e8f0", "thiscall", "p"),
    'C_game::LoadSavedGame(C_chunk&)': ("0x0069c610", "thiscall", "b"),
    'C_game::RestartMission(bool)': ("0x0069c660", "thiscall", "v"),
    'C_game::LoadGame(C_chunk&)': ("0x0069d290", "thiscall", "b"),
    'C_game::SaveGame(C_chunk&)': ("0x0069cbb0", "thiscall", "b"),
    'C_game::SetPaused(bool)': ("0x0069bb80", "thiscall", "v"),
    'C_game::C_game()': ("0x006987e0", "thiscall", "p"),
    'C_Console::AddLine(char const*)': ("0x00744cd0", "thiscall", "v"),
    'C_GameApp::PostCommand(int, int, int, bool)': ("0x0072b590", "thiscall", "v"),
    'C_NetGame::ResetPlayerStats()': ("0x0072ec60", "thiscall", "v"),
    'C_NetGame::ResetReplication(bool)': ("0x007319e0", "thiscall", "v"),
    'C_NetGame::FlipSessionParity()': ("0x00730e10", "thiscall", "v"),
    'C_NetGame::Close(bool)': ("0x0072e8b0", "thiscall", "v"),
    'C_NetGame::Process(int, bool)': ("0x0072c9a0", "thiscall", "v"),
    'C_SoundModule::SetMasterVolume(float)': ("0x00433550", "vt+0x84", "f"),
    'C_CameraModule::SetSpecialMode(int, bool, int)': ("0x0046cb20", "vt+0x44", "v"),
    'C_GameProfile::IsLanguage(char const*)': ("0x006b6a70", "thiscall", "b"),
    'C_GameProfile::GetObjectiveStatus(int, int, int, int)': ("0x006b6820", "thiscall", "i"),
    'C_SoundModule::CrossfadeMusic(int, int, int)': ("0x00436f10", "vt+0x6C", "v"),
    'C_SoundModule::GetDubbingSampleSize(int)': ("0x004326c0", "vt+0x94", "i"),
    'C_SoundModule::Play(S_SoundRequest const&)': ("0x00433fa0", "vt+0x54", "i"),
    'C_SoundModule::PlayMusic(int)': ("0x00436f60", "vt+0x68", "v"),
    'C_SoundModule::AddListener(I3D_frame*, void ( stdcall*)(S_HeardSound const*))': ("0x00433ed0", "vt+0x44", "i"),
    'C_SoundModule::RemoveListener(int)': ("0x00433e80", "vt+0x40", "v"),
    'C_Bird::C_Bird(I3D_frame*, bool)': ("0x004797c0", "thiscall", "p"),   # (this returned)
    'C_Bird::~C_Bird()': ("0x004799e0", "thiscall", "v"),
    'C_Bird::Update(int)': ("0x0047a2e0", "thiscall", "b"),
    'C_Bird::FlyAway()': ("0x0047a2f0", "thiscall", "v"),
    'C_TSExplosion::Trigger(int)': ("0x0060fb10", "thiscall", "v"),
    'C_TeamManager::GetFormation(C_Human*, bool)': ("0x00461290", "thiscall", "p"),
    'C_TeamManager::DestroyFormation(C_Formation*)': ("0x00461390", "thiscall", "v"),
    'C_TeamManager::RemoveFromFormation(C_Human*)': ("0x00461240", "thiscall", "b"),
    'C_TrackModule::CreatePlayer(char const*, I3D_frame*, I3D_frame*)': ("0x00401b20", "thiscall", "p"),
    'C_CameraModule::IsGameCamera(I3D_frame*)': ("0x00465ee0", "vt+0x4C", "b"),
    'C_CameraModule::GetState()': ("0x00465070", "vt+0x7C", "b"),
    'C_CameraModule::SetTarget(I3D_frame*, int)': ("0x00465b20", "vt+0x74", "v"),
    'C_MeleeTracker::SetOptimized(bool)': ("0x005d5870", "thiscall", "v"),
    'C_MeleeTracker::ResetAI()': ("0x0041d790", "thiscall", "v"),
    'C_ScriptModule::EndCutscene()': ("0x00423eb0", "thiscall", "v"),
    'C_ScriptModule::RotateFrame(I3D_frame*, int, int, int)': ("0x004274a0", "thiscall", "v"),
    'C_ScriptModule::RunCutscene(int)': ("0x00423c70", "thiscall", "v"),
    'C_ScriptModule::AssignScript(I3D_frame*, char const*)': ("0x00427730", "thiscall", "b"),
    'C_ScriptModule::RestoreFrame(I3D_frame*)': ("0x00423b40", "thiscall", "v"),
    'C_ScriptModule::AddPauseSound(char const*)': ("0x00428d10", "thiscall", "v"),
    'C_ScriptModule::RememberFrame(I3D_frame*, unsigned int)': ("0x00423670", "thiscall", "v"),
    'C_ScriptModule::RegisterDuplicate(I3D_frame*)': ("0x00424420", "thiscall", "b"),
    'C_ScriptModule::RegisterSoundFrame(I3D_frame*)': ("0x00423980", "thiscall", "v"),
    'C_ScriptModule::UnregisterDuplicate(I3D_frame*)': ("0x00424490", "thiscall", "b"),
    'C_ScriptModule::RegisterAnimatedModel(I3D_frame*)': ("0x00424260", "thiscall", "b"),
    'C_ScriptModule::UnregisterAnimatedModel(I3D_frame*)': ("0x00424310", "thiscall", "b"),
    'C_StaticWeapon::SetState(int)': ("0x006059b0", "thiscall", "v"),
    'C_TShiftModule::GetEntry(I3D_mesh const*)': ("0x0048e780", "thiscall", "p"),
    'C_DocumentPlace::SetState(int)': ("0x0060eac0", "thiscall", "v"),
    'C_FowlGenerator::Start(bool, int)': ("0x005bb140", "thiscall", "v"),
    'C_HumanMovement::ResetToFrame()': ("0x0041d800", "thiscall", "v"),
    'C_PlayerProfile::GetDiary()': ("0x006ae7c0", "thiscall", "p"),
    'C_ResourceCache<I3D_animation_set>::Get(char const*, I3D_animation_set**, void ( fastcall*)(char const*, void*), void*)':
        ("0x0041fc10", "thiscall", "i"),
    'C_AnimationActor::Stop(bool)': ("0x005b55e0", "thiscall", "v"),
    'C_ExplosivePlace::SetState(int)': ("0x0060d300", "thiscall", "v"),
    'C_FormationShape::SetType(E_FormationType)': ("0x00597420", "thiscall", "v"),
    'C_FormationShape::SetScale(S_vector const&)': ("0x005977f0", "thiscall", "v"),
    'C_ParticlesModule::Create(int, S_matrix const&, I3D_frame*, bool, bool)': ("0x004451b0", "thiscall", "i"),
    'C_ParticlesModule::Finish(int)': ("0x004458d0", "thiscall", "v"),
    'C_ParticlesModule::Destroy(int)': ("0x00445800", "thiscall", "v"),
    # the shots (sh_diff)
    'C_ParticlesModule::ToggleEmission(int, int)': ("0x004458b0", "thiscall", "v"),
    'C_FirstPersonView::GetBlastDummy()': ("0x00492900", "thiscall", "p"),
    'C_FirstPersonView::GetCartridgeDummy()': ("0x004928d0", "thiscall", "p"),
    'C_VersionKeeper::Damage(int, I3D_frame**, E_VersionEffects)': ("0x0043b000", "thiscall", "b"),
    'C_VersionMaster::DamageFrame(I3D_frame*, int)': ("0x0043c660", "thiscall", "b"),
    'C_Car::GetHitMaterial(S_vector const&, S_vector const&)': ("0x004dbed0", "thiscall", "i"),
    'C_Team::NotifyGrenadeThrown(S_vector const&, S_vector const&, C_Actor*)': ("0x0045eab0", "thiscall", "v"),
    'C_CollisionWorld::QuerySegment(S_CollisionQuery&) const': ("0x006ff510", "thiscall", "i"),
    'C_Human::GetFacingDir() const': ("0x005a80d0", "thiscall", "p"),
    'C_CheckpointNetwork::Get(int)': ("0x0051d5a0", "thiscall", "p"),
    'C_CheckpointNetwork::Join(char const*, char const*)': ("0x0051f490", "thiscall", "b"),
    'C_CheckpointNetwork::Separate(char const*, char const*)': ("0x0051f5a0", "thiscall", "b"),
    'C_TemporaryActorsList::CreateDebris(I3D_frame*, S_vector const&, S_vector const&)': ("0x00479450", "thiscall", "p"),
    'C_MeleeTrackerMovement::SetOptimizedController(bool)': ("0x005c86c0", "thiscall", "v"),
    'C_Car::SendFuel()': ("0x004db310", "thiscall", "v"),
    'C_Door::Lock(int)': ("0x005ff650", "thiscall", "b"),
    'C_Door::Unlock(int)': ("0x005ff5f0", "thiscall", "b"),
    'C_Door::SetState(int, bool, bool, int)': ("0x005ff4b0", "thiscall", "v"),
    'C_Item::GetFrame(int)': ("0x007d3f00", "thiscall", "p"),
    'C_Pike::SetState(int)': ("0x005b8ea0", "thiscall", "v"),
    'C_Team::SetNPCMember(C_Human*, bool)': ("0x0045d100", "thiscall", "v"),
    'C_Team::ReturnControl()': ("0x0045da40", "thiscall", "v"),
    'C_game::RestoreMusic(bool)': ("0x0069ec40", "thiscall", "v"),
    'C_game::GetCameraModule()': ("0x0069a620", "thiscall", "p"),
    'C_game::ShowBinocularsView(bool)': ("0x0069a7a0", "thiscall", "v"),
    'C_game::ShowFirstPersonView(bool)': ("0x0069a770", "thiscall", "v"),
    'C_game::Print(char const*, ...)': ("0x0069c2b0", "cdecl", "v"),
    'C_game::PlayAvi(char const*)': ("0x0069e8b0", "thiscall", "v"),
    'C_Diary::AddText(int)': ("0x006a7ad0", "thiscall", "v"),
    'C_Human::SetTexture(char const*)': ("0x005a87c0", "thiscall", "v"),
    'C_Human::SetAlarmType(unsigned int, bool)': ("0x005af150", "thiscall", "v"),
    'C_Human::SetAIOptimized(int)': ("0x005af5c0", "thiscall", "v"),
    'C_Human::SetHealthPercent(int)': ("0x005a6060", "thiscall", "v"),
    'C_Human::RemoveItemsFromStore(int)': ("0x005a7b30", "thiscall", "v"),
    'C_Human::ResetAI()': ("0x005af450", "thiscall", "v"),
    'C_Human::Suspend(bool)': ("0x005af570", "thiscall", "v"),
    'C_VertexAnimModule::FindAnimation(C_str const&)': ("0x00473e30", "thiscall", "p"),
    'C_VertexAnimModule::RemovePlayer(S_VertexAnimPlayer*, bool)': ("0x004746b0", "thiscall", "v"),
    'S_VertexAnimPlayer::Init(I3D_frame*, S_VertexAnimation*)': ("0x00473790", "thiscall", "v"),
    'S_VertexAnimPlayer::Reset()': ("0x004737c0", "thiscall", "v"),
    # (ECX the start, EDX the end, then the two colours.)
    'DrawDebugLine(float const*, float const*, unsigned int, unsigned int)': ("0x0071fad0", "fastcall", "v"),
    'C_Actor::Reactivate(bool)': ("0x00610710", "thiscall", "v"),
    'C_CollisionWorld::TestBoxSweep(I3D_bbox const&, S_matrix const&, S_matrix const&, S_vector4 const&, S_vector const&, S_vector const&, unsigned int, unsigned int) const':
        ("0x007189b0", "thiscall", "b"),
    'C_CheckpointNetwork::FindNearestPoint(S_vector, float, float) const': ("0x0051d5c0", "thiscall", "i"),
    'C_CheckpointNetwork::FindPath(int, int, std::vector<unsigned short, std::allocator<unsigned short> >*, unsigned int)': ("0x005223b0", "thiscall", "b"),
    'C_Radio::SetState(int)': ("0x0060b570", "thiscall", "v"),
    'C_Train::FollowTrack(char const*)': ("0x005bd490", "thiscall", "v"),
    'C_Train::Start()': ("0x005bc970", "thiscall", "v"),
    'C_Debris::Setup(S_RigidBodyParams const&, bool)': ("0x005fdc50", "thiscall", "v"),
    'C_Switch::SetState(int)': ("0x006136f0", "thiscall", "v"),
    'C_Vehicle::Reset(unsigned char)': ("0x004e95b0", "thiscall", "v"),
    'C_Vehicle::Restart(float, bool)': ("0x004e9db0", "thiscall", "v"),
    'C_Vehicle::SetFuel(float)': ("0x004f2670", "thiscall", "b"),
    'C_Vehicle::SetEngine(bool, bool)': ("0x004f2530", "thiscall", "b"),
    'C_WireCut::Cut(S_vector const&, bool)': ("0x005e2510", "thiscall", "b"),
    'C_TeamBase::GetAliveCount() const': ("0x004622c0", "thiscall", "i"),
    'C_TeamBase::GetMemberCount() const': ("0x00462300", "thiscall", "i"),
    'C_TeamBase::GetMember(int) const': ("0x004619f0", "thiscall", "p"),
    'C_GameProfile::GetDifficulty() const': ("0x006b6a20", "thiscall", "i"),
    'C_GameProfile::IsCooperativeGame() const': ("0x006b69d0", "thiscall", "b"),
    'C_ActorsModule::GetActorById(int) const': ("0x00475d50", "thiscall", "p"),
    'C_ActorsModule::GetActor(int) const': ("0x00475dd0", "thiscall", "p"),
    'C_TShiftModule::HasFrame(I3D_frame const*) const': ("0x0048e2d0", "thiscall", "b"),
    'C_CheckpointNetwork::Find(char const*) const': ("0x0051e1a0", "thiscall", "i"),
    'C_TemporaryActorsList::IsItemInRange(int, S_vector const&, int) const': ("0x00478a20", "thiscall", "b"),
    'C_LightMapGroupsModule::FindGroup(char const*) const': ("0x0041d5e0", "thiscall", "p"),
    'C_Car::IsDestroyed() const': ("0x004ddcf0", "thiscall", "b"),
    'C_Team::GetActivePlayer() const': ("0x0045d1d0", "thiscall", "p"),
    'C_Team::HasItem(int) const': ("0x0045e9a0", "thiscall", "b"),
    'C_game::IsBinocularsView() const': ("0x0069a7b0", "thiscall", "b"),
    'C_game::IsFirstPersonView() const': ("0x0069a780", "thiscall", "b"),
    'C_Human::SeesFriend() const': ("0x005af640", "thiscall", "b"),
    'C_Human::GetAlarmType() const': ("0x005af170", "thiscall", "i"),
    'C_Human::IsSpectating() const': ("0x005a63f0", "thiscall", "b"),
    'C_Human::IsUnconscious() const': ("0x005a6380", "thiscall", "b"),
    'C_Human::GetHealthPercent() const': ("0x005a5ff0", "thiscall", "i"),
    'C_Human::GetControllerType() const': ("0x005a5fe0", "thiscall", "i"),
    'C_Human::GetTeam(bool) const': ("0x005a8820", "thiscall", "i"),
    'C_Human::FindItem(int, int*) const': ("0x005a78f0", "thiscall", "p"),
    'C_Human::FindItemByUid(int) const': ("0x005a6ff0", "thiscall", "p"),
    'C_Human::RemoveItem(int, bool)': ("0x005a7b70", "thiscall", "v"),
    'C_Actor::CopyFrom(C_Actor const*)': ("0x006101f0", "thiscall", "v"),
    'C_Human::IsInPlay() const': ("0x005a63b0", "thiscall", "b"),
    'C_Human::SeesEnemy() const': ("0x005af620", "thiscall", "b"),
    'C_WireCut::IsCut() const': ("0x005e24c0", "thiscall", "b"),
    # (RandFloat: an import of the engine's on the original's side; its thunk is patched.)
    'RandFloat': ("0x007e5302", "cdecl", "f"),
    # Script part 4: the actor scripts' (actor_scripts.cpp; C_HumanScript / C_MeleeTrackerScript::ExecuteCommand).
    'C_HumanWork::SetWorkingFrame(I3D_frame*, bool)': ("0x0077fb70", "thiscall", "v"),
    'C_AIController::Drive(int, float, int)': ("0x00577a60", "thiscall", "v"),
    'C_Bike::Drive(int, float, I3D_frame*)': ("0x005d8f60", "thiscall", "v"),
    'C_MeleeTrackerAI::MoveTo(unsigned short)': ("0x005cf700", "thiscall", "v"),
    'C_MeleeTrackerAI::Attack(I3D_frame*)': ("0x005cf7c0", "thiscall", "v"),
    'C_MeleeTrackerAI::SetModeRun()': ("0x005cf820", "thiscall", "v"),
    'C_MeleeTrackerAI::SetModeWalk()': ("0x005cf830", "thiscall", "v"),
    'C_MeleeTrackerAI::SetModeLie()': ("0x005cf840", "thiscall", "v"),
    'C_MeleeTrackerAI::SetModeStand()': ("0x005cf850", "thiscall", "v"),
    'C_MeleeTrackerAI::SetAggressive()': ("0x005cf890", "thiscall", "v"),
    'C_MeleeTrackerAI::SetDefensive()': ("0x005cf8a0", "thiscall", "v"),
    'C_MeleeTrackerAI::Suspend(bool)': ("0x005cf930", "thiscall", "v"),
    'C_MeleeTrackerAI::SetOptimized(bool)': ("0x005cf950", "thiscall", "v"),
    'C_MeleeTrackerAI::SetSightRange(int)': ("0x005cf980", "thiscall", "v"),
    'C_MeleeTrackerAI::SetHearRange(int)': ("0x005cf990", "thiscall", "v"),
    'C_MeleeTrackerAI::SetOwner(I3D_frame*)': ("0x005cf9b0", "thiscall", "v"),
    'C_MeleeTrackerScriptedAI::SetBarking(bool)': ("0x005cfbb0", "thiscall", "i"),
    'C_CheckpointNetwork::GetReachable(S_Checkpoint const*, float, std::vector<unsigned short, std::allocator<unsigned short> >*)':
        ("0x00520860", "thiscall", "b"),
    'C_CheckpointNetwork::GetNeighbours(int, float, std::vector<unsigned short, std::allocator<unsigned short> >*)':
        ("0x00520830", "thiscall", "b"),
    'C_CheckpointNetwork::FindNearest(S_vector, float, float) const': ("0x0051d780", "thiscall", "i"),
    # (Formation part 1.)
    'C_CheckpointNetwork::FindNearestType15(S_vector, float, float) const': ("0x0051d970", "thiscall", "i"),
    'C_Car::GetSeatEntry(int, S_vector4*, S_vector4*)': ("0x004da420", "thiscall", "b"),
    'C_Submarine::FindExit(int, S_vector4*, S_vector4*, bool)': ("0x005e0530", "thiscall", "b"),
    'GetSubmarines()': ("0x005de7b0", "stdcall", "p"),
    'C_Human::SetLeader(C_Human*)': ("0x005a91a0", "thiscall", "v"),
    'S_HumanBody::GetClimbState() const': ("0x005ac2b0", "thiscall", "i"),
    'C_SquadController::SetCombatOrder(int)': ("0x005380c0", "thiscall", "v"),
    'C_Human::FindCheckpoint(char const*) const': ("0x005af210", "thiscall", "i"),
    'C_Human::IssueCommand(S_HumanCommand const&)': ("0x005a45b0", "thiscall", "v"),
    'C_Human::SetControllerAIMode(int)': ("0x005a5ca0", "thiscall", "v"),
    'C_Human::CreateItemInStore(int, int)': ("0x005af760", "thiscall", "v"),
    'C_Human::SetAlarm(bool)': ("0x005af190", "thiscall", "v"),
    'C_Human::MoveTo(int, int)': ("0x005af1d0", "thiscall", "v"),
    'C_Human::AttackMoveTo(int, int)': ("0x005af1b0", "thiscall", "v"),
    'C_Human::AttackActor(C_Actor*, int, bool, int)': ("0x005af230", "thiscall", "v"),
    'C_Human::AttackFrame(I3D_frame*, int, bool, int)': ("0x005af250", "thiscall", "v"),
    'C_Human::MoveToAlarm(int)': ("0x005af6e0", "thiscall", "v"),
    'C_Human::Reload()': ("0x005af4f0", "thiscall", "v"),
    'C_Human::StopAction()': ("0x005af430", "thiscall", "v"),
    'C_Human::SetAnimation(char const*, int, int, bool)': ("0x005af780", "thiscall", "v"),
    'C_Human::TurnAt(I3D_frame*)': ("0x005af660", "thiscall", "v"),
    'C_Human::LookAround(int)': ("0x005af6a0", "thiscall", "v"),
    'C_Human::SetWaitForPlayer(bool, float, float, bool)': ("0x005af5e0", "thiscall", "v"),
    'C_Human::SetSniper(bool, float)': ("0x005af700", "thiscall", "v"),
    'C_Human::SetMoveModeRun()': ("0x005af270", "thiscall", "v"),
    'C_Human::SetMoveModeWalk()': ("0x005af290", "thiscall", "v"),
    'C_Human::SetMoveModeSilence()': ("0x005af2b0", "thiscall", "v"),
    'C_Human::SetMoveModeGuard()': ("0x005af2d0", "thiscall", "v"),
    'C_Human::SetMoveModeLie()': ("0x005af2f0", "thiscall", "v"),
    'C_Human::SetMoveModeCrouch()': ("0x005af310", "thiscall", "v"),
    'C_Human::SetMoveModeStand()': ("0x005af330", "thiscall", "v"),
    'C_Human::SetMoveModeStandFast()': ("0x005af350", "thiscall", "v"),
    'C_Human::SetAIMode(int)': ("0x005af3f0", "thiscall", "v"),
    'C_Human::TakeWeapon()': ("0x005af4b0", "thiscall", "v"),
    'C_Human::HolsterWeapon()': ("0x005af4d0", "thiscall", "v"),
    'C_Human::RaiseWeapon()': ("0x005af740", "thiscall", "v"),
    'C_Human::LowerWeapon()': ("0x005af750", "thiscall", "v"),
    'C_Human::PickObject(I3D_frame*, bool)': ("0x005af470", "thiscall", "v"),
    'C_Human::DropObject()': ("0x005af490", "thiscall", "v"),
    'C_Human::PlayActivity(int)': ("0x005af510", "thiscall", "i"),
    'C_Human::PlayActivity(int, I3D_frame*)': ("0x005af530", "thiscall", "i"),
    'C_Human::ActivityTurk()': ("0x005af390", "thiscall", "v"),
    'C_Human::Sit(I3D_frame*)': ("0x005af370", "thiscall", "v"),
    'C_Human::EnableEvents()': ("0x005af3d0", "thiscall", "v"),
    'C_Human::DisableEvents()': ("0x005af3b0", "thiscall", "v"),
    # Script parts 6 and 7: the script module's (script_module.cpp, script_module_save.cpp; mod_diff.cpp).
    'ResetSpeechSlots()': ("0x0071e680", "cdecl", "v"),
    'AttachModelUpdateHook(I3D_frame*)': ("0x007764d0", "fastcall", "v"),
    'DetachModelUpdateHook(I3D_frame*)': ("0x00776520", "fastcall", "v"),
    'C_BitStream::ReadString(char*, int)': ("0x0073d470", "thiscall", "v"),
    'C_BitStream::ReadBits(int)': ("0x0073d3d0", "thiscall", "i"),
    'C_Interface::OpenCommandMap(bool)': ("0x0049f410", "thiscall", "v"),
    'C_HumanVisual::RemoveShadow()': ("0x007590c0", "thiscall", "v"),
    'C_ActorsModule::SetActorActive(C_Actor*, bool)': ("0x00475ec0", "thiscall", "v"),
    # (A static member: the port's cdecl, the original's __fastcall: ECX the dubbing, EDX the frame.)
    'C_HumanMovement::PlayDubbing(int, I3D_frame*, C_Human*, float, float)': ("0x00786a70", "fastcall", "v"),
    'C_HumanMovement::UpdateModelNames()': ("0x00786b30", "thiscall", "v"),
    'C_QuickMessages::ShowDubbing(int, int)': ("0x0048f180", "thiscall", "v"),
    'C_QuickMessages::SetSubtitle(int)': ("0x0048f080", "thiscall", "v"),
    'C_QuickMessages::ShowSubtitles(bool)': ("0x0048ee50", "thiscall", "v"),
    'C_ResourceCache<I3D_model>::OpenInto(I3D_model*, char const*, unsigned int, void*, void*, int)':
        ("0x004290a0", "thiscall", "i"),
    'C_ResourceCache<I3D_sound>::OpenInto(I3D_sound*, char const*, unsigned int, void*, void*, int)':
        ("0x0044a1c0", "thiscall", "i"),
    'C_game::GetLightIntensity(S_vector const&, I3D_sector*, bool)': ("0x0069eca0", "thiscall", "f"),
    'RgbToHsv(float const*, float*)': ("0x006e9fe0", "fastcall", "v"),     # (ECX the colour, EDX the answer)
    'HsvToRgb(float const*, float*)': ("0x006ea100", "fastcall", "v"),
    'C_AnimationActor::SetCollisionsOn(bool)': ("0x005b54c0", "thiscall", "v"),
    'C_LightMapGroupsModule::SetFrameLightmap(I3D_frame*, int)': ("0x0048d270", "thiscall", "v"),
    'C_LightMapGroupsModule::SetGroupLightmap(S_LightmapGroup const*, int)': ("0x0048d4e0", "thiscall", "v"),
    'C_Team::UpdateCameraTarget()': ("0x0045dac0", "thiscall", "v"),
    'C_game::AddAnimatedModel(I3D_frame*)': ("0x0069a5b0", "thiscall", "v"),
    'C_game::RemoveAnimatedModel(I3D_frame*)': ("0x0069a630", "thiscall", "v"),
    'C_Human::SetScripted(bool)': ("0x005a3df0", "thiscall", "v"),
    'C_NetGame::CreateMessage(int, int)': ("0x0072c280", "thiscall", "p"),
    'C_NetGame::SendNetMessage(C_BitStream*)': ("0x0072c360", "thiscall", "v"),
    'C_CommandPanel::IsOpen() const': ("0x004b6180", "thiscall", "b"),
    'C_Human::IsAISuspended() const': ("0x005a5d30", "thiscall", "b"),
    # (Script part 7: LS3DF's; the original's import thunk is patched.)
    'GetIGraph': ("0x007e530e", "cdecl", "p"),
    # (Camera parts: the camera module's calls.)
    'PoseGetRoll(S_matrix const&)': ("0x007a36c0", "cdecl", "f"),
    'SegmentDistance2(S_vector const&, S_vector const&, S_vector const&, float*)': ("0x00581210", "fastcall", "f"),
    'CollisionSphereTest(S_vector const&, S_vector const&, float, S_vector*, S_vector*, unsigned int, unsigned int)':
        ("0x00718900", "stdcall", "p"),
    'CollisionSlideSphere(S_vector const&, S_vector const&, float, S_vector&, S_vector*, unsigned int, unsigned int)':
        ("0x00718930", "stdcall", "p"),
    'C_Controls::GetValue(int, bool)': ("0x006c76a0", "thiscall", "f"),
    'S_HumanBody::RemoveCollision(bool)': ("0x005ac1c0", "thiscall", "v"),
    'S_HumanBody::RestoreCollision(bool)': ("0x005ac1b0", "thiscall", "v"),
    # The sound module's (sd_diff.cpp): the speech slots, the listener's sector.
    'StopFrameSpeech(I3D_frame*)': ("0x0071e830", "fastcall", "v"),
    'FindFreeSpeechSlot()': ("0x0071e2c0", "cdecl", "i"),
    'AttachSpeechSlot(int, C_Human*)': ("0x0071e300", "fastcall", "v"),
    'AttachSpeechSlot(int, I3D_frame*)': ("0x0071e860", "fastcall", "v"),
    'PlaySpeechSlot(int, int, float, float, bool, bool)': ("0x0071ec30", "fastcall", "v"),
    'C_Human::IsInWater() const': ("0x005a6420", "thiscall", "b"),
    'C_CameraModule::GetListenerSector()': ("0x004650c0", "vt+0x8C", "p"),
    'S_HumanBody::GetSector() const': ("0x005ac4c0", "thiscall", "p"),
    'C_GameProfile::GetDetailSettings()': ("0x006b6a60", "thiscall", "p"),
    'C_PlayerOptions::IsEnabled(int) const': ("0x006b3700", "thiscall", "b"),
    'C_HumanMovement::SetCameraUnderWater(bool)': ("0x00786b20", "fastcall", "v"),
    'C_HumanMovement::GetHeadWater(bool*, float*) const': ("0x00786510", "thiscall", "b"),
    'C_FirstPersonView::Show(bool)': ("0x00491fd0", "thiscall", "v"),
    'C_Human::SetUnknown94(float)': ("0x005a9760", "thiscall", "v"),
    'C_Human::GetViewDir() const': ("0x005a80e0", "thiscall", "p"),
    'C_Human::GetStatFactor(int) const': ("0x005a6530", "thiscall", "f"),
    'C_Human::IsLocalPlayer() const': ("0x005a0890", "thiscall", "b"),
    'C_Human::GetPlayerViewMode() const': ("0x005a8170", "thiscall", "i"),
    'C_Human::IsPlayerHoldingBreath() const': ("0x005a6430", "thiscall", "b"),
    'C_CollisionWorld::RayTest(S_vector const&, S_vector const&, S_vector*, S_vector*, unsigned int, unsigned int) const':
        ("0x006f8060", "thiscall", "p"),
    'C_Team::GetSelectedMember() const': ("0x0045d160", "thiscall", "p"),
    'C_Vehicle::GetCameraOffset(S_vector*) const': ("0x004f3630", "thiscall", "v"),
    # (Mission loader part 1: the loader's calls.)
    'InitCarSurfaces()': ("0x004d57a0", "stdcall", "b"),
    'LoadTyres()': ("0x004d6900", "stdcall", "b"),
    'LoadCheckpointNetwork(C_chunk*, C_CheckpointNetwork*)': ("0x00523c00", "stdcall", "i"),
    'EnsureHumanAnimTablesLoaded()': ("0x007837b0", "stdcall", "b"),
    'C_Checkpoints::Clear()': ("0x00523e10", "thiscall", "v"),
    # (A namespace's function: the port's cdecl, the original's __fastcall: ECX the flag.)
    'ModuleManager::BroadcastLoadMissionData(bool)': ("0x0048dbf0", "fastcall", "v"),
    'C_ActorsModule::CreateActor(E_ActorType, I3D_frame*, bool, int)': ("0x004759c0", "thiscall", "p"),
    'C_ActorsModule::DestroyActor(C_Actor*, bool)': ("0x00475c50", "thiscall", "v"),
    # (Mine part 1.) The temporary actors' list and its messages (members of g_temporaryActors there, 0x0089b5d0; the
    # port's messages are free functions: their stack arguments decode as stdcall's, ECX left out).
    'C_TemporaryActorsList::DestroyActor(C_Actor*)': ("0x00477190", "thiscall", "v"),
    'CreateTempActorMessage(int, bool)': ("0x00478780", "stdcall", "p"),
    'SendTempActorMessage(C_BitStream*)': ("0x00478880", "stdcall", "v"),
    'C_ActorsModule::GetHuman(int) const': ("0x00475e00", "thiscall", "p"),
    'C_ShotManager::PlayExplosion(S_vector const&, S_vector const&, int, int, int)': ("0x00451a80", "thiscall", "v"),
    'C_ShotManager::Explode(C_Actor*, S_vector const&, float, float, int)': ("0x00451990", "thiscall", "v"),
    'C_LoaderScreen::SetProgress(int, float)': ("0x006c9920", "thiscall", "v"),
    'C_LoaderScreen::FinishLoading()': ("0x006c9900", "thiscall", "v"),
    'C_LoaderScreen::Start(char const*, bool, bool, bool, C_MissionDef const*)': ("0x006c9990", "thiscall", "v"),
    'C_CollisionWorld::Load(char const*, bool)': ("0x006ee940", "thiscall", "v"),
    'C_ParticlesModule::LoadStaticEmitters()': ("0x00445d90", "thiscall", "v"),
    'C_LightMapGroupsModule::LoadGroups(C_chunk*)': ("0x0048cd70", "thiscall", "b"),
    'C_game::FreeMission()': ("0x0069a6a0", "thiscall", "v"),
    # (Junkers part 1: the bomber's calls.)
    'C_Actor::C_Actor(E_ActorType)': ("0x00610070", "thiscall", "v"),
    'C_Actor::~C_Actor()': ("0x00610170", "thiscall", "v"),
    'C_Actor::Activate(bool)': ("0x00610240", "thiscall", "v"),
    'C_Actor::Deactivate(bool)': ("0x00610510", "thiscall", "v"),
    'C_Actor::SaveGame(C_chunk&)': ("0x00610780", "thiscall", "b"),
    'C_Actor::LoadGame(C_chunk&)': ("0x00610a80", "thiscall", "b"),
    'C_Actor::SetFrame(I3D_frame*)': ("0x00610200", "thiscall", "b"),
    'CollisionRayTest(S_vector const&, S_vector const&, S_vector*, S_vector*, unsigned int, unsigned int)':
        ("0x00718770", "stdcall", "p"),
    'C_CollisionWorld::RayTestStatic(S_vector const&, S_vector const&, S_vector*, S_vector*, unsigned int) const':
        ("0x006f6c40", "thiscall", "p"),
    'C_CollisionWorld::AddVolume(S_CollisionVolume*)': ("0x006ef7b0", "thiscall", "v"),
    'C_CollisionWorld::RemoveVolume(S_CollisionVolume*)': ("0x006ef9b0", "thiscall", "v"),
    'C_CollisionWorld::MoveVolume(S_CollisionVolume*)': ("0x006efbc0", "thiscall", "v"),
    # (The out vector: each side's layout, filled by the test's answer.)
    'C_CollisionWorld::GetFramePrimitives(I3D_frame const*, std::vector<void*, std::allocator<void*> >&) const':
        ("0x006fba30", "thiscall", "i"),
    # Item actor part 1 (it_diff.cpp). (FreeFrameData: ECX the frame. The rigid body: logged; the original calls its
    # virtuals through its vtable, the test's there.)
    'FreeFrameData(I3D_frame*)': ("0x006e9ef0", "thiscall", "v"),
    'C_RigidBody::C_RigidBody()': ("0x004c84a0", "thiscall", "v"),
    'C_RigidBody::~C_RigidBody()': ("0x004c8770", "thiscall", "v"),
    'C_RigidBody::SetFrame(I3D_frame*)': ("0x004c8820", "vt+0x00", "b"),
    'C_RigidBody::SaveGame(C_chunk&)': ("0x004cec60", "vt+0x0C", "b"),
    'C_RigidBody::LoadGame(C_chunk&)': ("0x004cef00", "vt+0x10", "b"),
    'C_RigidBody::Start()': ("0x004c8980", "vt+0x18", "v"),
    'C_RigidBody::Stop()': ("0x004c8ea0", "vt+0x1C", "v"),
    'C_RigidBody::Tick(unsigned int)': ("0x004c9000", "vt+0x24", "v"),
    'C_RigidBody::Setup(S_RigidBodyParams const&)': ("0x004cd6e0", "thiscall", "v"),
    'C_RigidBody::SetupWheel(S_WheelDebrisParams const&)': ("0x004cd550", "thiscall", "v"),
    'C_RigidBody::SetOwner(C_Actor*)': ("0x004c8250", "thiscall", "v"),
    'C_RigidBody::AddImpulse(S_vector const&, S_vector4 const&)': ("0x004ce7a0", "thiscall", "v"),
    # Spawn point part 1 (sp_diff.cpp). (IsSpawnBlocked: the position in ECX; FaceTargetZone a C_game member there, its
    # `this` unused: the stdcall shape; the soldier states' readers and writers ECX the message, EDX the state.)
    'GetGameApp()': ("0x006dcd10", "stdcall", "p"),
    'GetCameraModule()': ("0x00464e90", "stdcall", "p"),
    # (The original's Update calls it through the camera module's slot 0x88.)
    'C_CameraModule::GetHumanEffects()': ("0x004650a0", "vt+0x88", "p"),
    'C_CameraHumanEffects::IsTactical() const': ("0x00462770", "thiscall", "b"),
    'C_Human::GetStance() const': ("0x005a5d20", "thiscall", "i"),
    'FaceTargetZone(S_vector4*, S_vector4 const&, int)': ("0x0069e370", "stdcall", "v"),
    'IsSpawnBlocked(S_vector4 const&)': ("0x0069d970", "fastcall", "b"),
    'NetReadSoldierState(C_NetMessage*, S_SoldierState&, bool)': ("0x00727a30", "fastcall", "v"),
    'NetWriteSoldierState(C_NetMessage*, S_SoldierState&, bool)': ("0x00727850", "fastcall", "v"),
    'C_CameraModule::SetSpecialMode(int, bool, I3D_frame*)': ("0x0046cb20", "vt+0x44", "v"),
    'S_SquadSoldier::SplitStacks()': ("0x006a2f60", "thiscall", "v"),
    'S_SquadSoldier::PutItem(S_SoldierItem*, unsigned char, S_SoldierItem const&)': ("0x006a3350", "thiscall", "p"),
    'C_Team::SelectMember(C_Human*)': ("0x0045da60", "thiscall", "v"),
    'C_game::SetCameraMode(int)': ("0x0069ad20", "thiscall", "v"),
    'C_game::OnPlayerSpawned(int, C_Human*)': ("0x0069e560", "thiscall", "v"),
    'C_Human::SetPlayerTeam(int, bool)': ("0x005a8800", "thiscall", "v"),
    'C_Human::Setup(S_SoldierState&, int, int, int const*, int)': ("0x0059edc0", "thiscall", "v"),
    'C_MPZone::PickSpawnPosition(S_vector4*, S_vector4*, bool)': ("0x005ed700", "thiscall", "b"),
    'C_GameApp::SendGameMessage(int, int, int, int, bool)': ("0x0072a480", "thiscall", "v"),
    'C_NetGame::LockPlayers()': ("0x0072f040", "thiscall", "p"),
    'C_NetGame::UnlockPlayers()': ("0x0072f100", "thiscall", "v"),
    'C_NetGame::UpdateVoiceTeam()': ("0x00724940", "thiscall", "v"),
    'C_NetGame::SetPlayer(int, int, char const*)': ("0x0072ed10", "thiscall", "v"),
    'C_ActorsModule::FindFreePlayerSlot() const': ("0x004759a0", "thiscall", "i"),
    'C_ActorsModule::FindRandomSpawnPoint(int, int) const': ("0x00475840", "thiscall", "p"),
    'C_NetMessage::ReadAxisAngle(S_vector&, float&, int)': ("0x0073da30", "thiscall", "v"),
    'C_NetMessage::WriteAxisAngle(S_vector const&, float, int)': ("0x0073d9e0", "thiscall", "v"),
    # MP zone part 1 (mz_diff.cpp).
    'C_Interface::SetObjectiveIcon(int, int)': ("0x0049f0c0", "thiscall", "v"),
    'C_game::SetObjectiveStatus(int, int)': ("0x0069bd30", "thiscall", "v"),
    'C_NetGame::AddTeamScore(int, float)': ("0x00730a20", "thiscall", "v"),
    'C_NetGame::GetLocalTeam()': ("0x00730880", "thiscall", "i"),
    'C_NetGame::AddScore(int, int)': ("0x0072f1a0", "thiscall", "v"),
    # (The air attack test's.)
    'C_CollisionWorld::SetIgnoredVolume(S_CollisionVolume*, int)': ("0x006efe40", "thiscall", "v"),
    'C_CollisionWorld::RayTestDynamic(S_vector const&, S_vector const&, S_vector*, S_vector*, unsigned int, unsigned int) const':
        ("0x006f7cc0", "thiscall", "p"),
    'C_CameraModule::GetCameraPos(int, S_vector4*)': ("0x00465a10", "vt+0x64", "b"),
    # (The heavy fire support test's.)
    'C_SoundModule::Stop(int*)': ("0x00437340", "vt+0x5C", "v"),
    'C_SoundModule::GetSound(int) const': ("0x004374a0", "vt+0x78", "p"),
    # (The train test's.)
    'C_SoundModule::RegisterSoundFrame(I3D_sound*, bool)': ("0x00432710", "vt+0x88", "p"),
    'S_SoundFrame::SetSectorFactor(float)': ("0x00432490", "thiscall", "v"),
    'S_Checkpoint::GetLink(int)': ("0x00524780", "thiscall", "p"),
    # (The seat weapon test's.)
    'GetPhysicsModule()': ("0x00410630", "stdcall", "p"),
    'C_NetObject::QueueMessage(C_NetObjectMessage*, int, bool)': ("0x0073e970", "thiscall", "v"),
    'C_NetMessage::ReadQuantized(float*, S_NetQuantization const*, unsigned int)': ("0x0073d900", "thiscall", "v"),
    'C_NetMessage::WriteQuantized(float const*, S_NetQuantization const*, unsigned char)': ("0x0073d810", "thiscall", "b"),
    'C_NetMessage::GetSender(int) const': ("0x0073d770", "thiscall", "p"),
    'C_NetReplication::FindObject(int, bool)': ("0x0073f9c0", "thiscall", "p"),
    'C_WeaponItem::PlayShotSound(C_Actor*, I3D_frame*, bool)': ("0x007d5ee0", "thiscall", "v"),
    'C_ItemsModule::DestroyItem(C_Item*)': ("0x007dcd00", "thiscall", "v"),
    'C_ItemsModule::CreateFreeItem(int)': ("0x007d7f30", "thiscall", "p"),
    'C_ShotManager::FireBulletFrom(C_Human*, C_WeaponItem*, S_vector const&, S_vector const&, I3D_frame*, I3D_frame*, bool, unsigned int, int)':
        ("0x00450d30", "thiscall", "v"),
    'C_ShotManager::FireProjectile(C_Actor*, C_Item*, S_vector const&, S_vector const&, I3D_frame*, int, bool, bool, unsigned int)':
        ("0x00451670", "thiscall", "v"),
    'C_CameraModule::GetCameraDir(int, S_vector4*)': ("0x00465b40", "vt+0x68", "b"),
    'C_SoundModule::GetGroup(int, int) const': ("0x004326d0", "vt+0x8C", "p"),
    'C_Car::IsSimulatedHere()': ("0x004de800", "thiscall", "b"),
    'C_Vehicle::ApplyImpulse(S_vector const&, S_vector const&, unsigned char, S_vector const&)': ("0x004f2790", "thiscall", "v"),
    'C_Human::SetViewDir(S_vector4 const&)': ("0x005a84e0", "thiscall", "v"),
    'C_Human::SetDisguise(float)': ("0x005a6250", "thiscall", "v"),
    'C_Human::MakeNoise()': ("0x005a6480", "thiscall", "v"),
    'C_TeamBase::IsMember(C_Human const*) const': ("0x00461a20", "thiscall", "b"),
    # (The static weapon test's.)
    'LoadActorItems(C_Actor*, C_chunk&)': ("0x007de5a0", "stdcall", "b"),
    'SaveActorItems(C_Actor*, C_chunk&)': ("0x007de3c0", "stdcall", "b"),
    'SendActorMessage(C_BitStream*)': ("0x004755b0", "stdcall", "v"),
    'CreateActorMessage(int, bool)': ("0x00475530", "stdcall", "p"),
    'C_HitZones::GetHitZone(C_Human*, S_vector const&, S_vector const&)': ("0x00455670", "thiscall", "i"),
    'C_NetObject::PopMessage(bool)': ("0x0073e9d0", "thiscall", "p"),
    'C_ItemsModule::CreateItem(int, int, C_Actor*, int)': ("0x007d7c70", "thiscall", "p"),
    'C_Human::NotifyShotAt(C_Actor*, S_vector const&)': ("0x005a5960", "thiscall", "v"),
    'C_Human::SetFacingDir(S_vector4 const&)': ("0x005a84d0", "thiscall", "v"),
    'C_Human::IsFriendOf(C_Actor const*) const': ("0x005a0ab0", "thiscall", "b"),
    'C_CheckpointNetwork::FindActorPoint(C_Actor const*) const': ("0x0051e690", "thiscall", "i"),
    # (The sight test's.)
    'C_MeleeTracker::OnSightEvent(int, int)': ("0x005d5cb0", "thiscall", "v"),
    'C_MeleeTracker::TestSight(C_Actor*, int*, float*)': ("0x005d64c0", "thiscall", "v"),
    'C_CollisionWorld::SetIgnoredVolumes(S_CollisionVolume**, unsigned int, int)': ("0x006efee0", "thiscall", "v"),
    'C_Human::OnSightEvent(int, int)': ("0x005a5250", "thiscall", "v"),
    'C_Human::TestSightOfHuman(C_Human*, int*, float*)': ("0x005a59d0", "thiscall", "v"),
    'C_Human::TestSightOfMeleeTracker(C_Actor*, int*, float*)': ("0x005a59a0", "thiscall", "v"),
    'C_ParticlesModule::CreateAt(int, S_vector const&, S_vector const&, I3D_frame*, bool, bool)':
        ("0x00445150", "thiscall", "i"),
    # GEffects part 1 (ge_diff.cpp). (The birds' are members of the birds' vector there, their `this` fixed: the
    # stdcall shape.)
    'UpdateBirds(int)': ("0x0047a700", "stdcall", "v"),
    'CollectBirds()': ("0x0047a790", "stdcall", "v"),
    'FreeBirds()': ("0x0047aa10", "stdcall", "v"),
    'FreeClouds()': ("0x00483de0", "cdecl", "v"),
    'LoadClouds()': ("0x00483e50", "cdecl", "v"),
    'RayTestPastBorders(S_vector4 const&, S_vector4 const&, S_vector4*, S_vector4*, unsigned int, unsigned int)':
        ("0x005e2cc0", "fastcall", "p"),
    # (Inlined by the original: C_ItemsModule::GetItemDef on the items module; the shadow cache's Get: the port's side
    # alone.)
    'GetItemDef(int)': ("", "cdecl", "p"),
    'C_ResourceCache<I3D_shadow>::Get(char const*, I3D_shadow**, void ( fastcall*)(char const*, void*), void*)':
        ("", "thiscall", "i"),
    # (Inlined by the original's module constructor and destructor.)
    'C_Decorators::C_Decorators()': ("", "thiscall", "v"),
    'C_Decorators::~C_Decorators()': ("", "thiscall", "v"),
    'C_Decorators::GetGroundCover(unsigned int)': ("0x0047b4c0", "thiscall", "f"),
    'C_Decorators::Free()': ("0x0047b090", "thiscall", "v"),
    'C_Decorators::Load()': ("0x0047c530", "thiscall", "v"),
    'C_Decorators::Start()': ("0x0047b0b0", "thiscall", "v"),
    'C_Decorators::Update(int)': ("0x0047bcc0", "thiscall", "v"),
    'C_MeshPlayer::C_MeshPlayer()': ("0x00484100", "thiscall", "v"),
    'C_MeshPlayer::~C_MeshPlayer()': ("0x004841e0", "thiscall", "v"),
    'C_MeshPlayer::Free()': ("0x00484ae0", "thiscall", "v"),
    'C_MeshPlayer::Load()': ("0x00484260", "thiscall", "v"),
    'C_MeshPlayer::Update(int)': ("0x00484a70", "thiscall", "v"),
    'C_Volumetrics::Free()': ("0x00482d70", "thiscall", "v"),
    'C_Volumetrics::Load()': ("0x00482a00", "thiscall", "v"),
    'C_Volumetrics::Prune(bool)': ("0x00482980", "thiscall", "v"),
    'C_Volumetrics::Render(int)': ("0x00482260", "thiscall", "v"),
    'C_CameraModule::SelectView(int)': ("0x0046c370", "vt+0x40", "v"),
    'C_CameraModule::SetViewDir(S_vector4 const&)': ("0x00465ea0", "vt+0x48", "v"),
    'C_CameraModule::SetSpecialMode(int, bool, float)': ("0x0046cb20", "vt+0x44", "v"),
    'C_HumanMovement::OnModelChanged()': ("0x00787080", "thiscall", "v"),
    'C_CameraHumanEffects::SetTactical(bool)': ("0x00462ae0", "thiscall", "v"),
    'C_Team::CollectVolumes(int)': ("0x0045d710", "thiscall", "v"),
    'C_Team::GetRandomVolume(int) const': ("0x0045d6d0", "thiscall", "p"),
    # Car part 1 (cr_diff.cpp). (PeriodicLinks_*, GetFrameMaterialId and CreateActorMessageEx: RET 8 / 4, the stdcall
    # shape.)
    'PeriodicLinks_Add(C_Actor*, int)': ("0x006e0080", "stdcall", "i"),
    'PeriodicLinks_Remove(int)': ("0x006e0220", "stdcall", "v"),
    'PeriodicLinks_SetRate(int, int)': ("0x006e03a0", "stdcall", "v"),
    'GetFrameMaterialId(I3D_frame const*)': ("0x00611090", "stdcall", "i"),
    'CreateActorMessageEx(int, bool)': ("0x00475570", "stdcall", "p"),
    'C_NetObject::GetProperty(int)': ("0x0073e690", "thiscall", "p"),
    'C_NetObject::Tick(float)': ("0x0073eaf0", "thiscall", "v"),
    'C_NetMessage::ReadDirection3D(S_vector&, int)': ("0x0073dae0", "thiscall", "v"),
    'C_NetMessage::WriteDirection3D(S_vector const&, int)': ("0x0073da90", "thiscall", "v"),
    'C_NetProperty::SetField(int, int)': ("0x0073e110", "thiscall", "v"),
    'C_NetProperty::SetFlags(unsigned int)': ("0x0073e0e0", "thiscall", "v"),
    'C_HumanLighting::Update(I3D_frame*, int, int)': ("0x0078a130", "thiscall", "v"),
    'C_VersionMaster::DamageAll(int, E_VersionEffects)': ("0x0043c6a0", "thiscall", "b"),
    # (The explosion wave's: the collision world's queries (answered by ew_diff, the original's vector filled in place)
    # and the camera's slot taking the explosion's place.)
    'C_CollisionWorld::GetVolumeAt(S_vector const&, unsigned int) const': ("0x006fbcf0", "thiscall", "p"),
    'C_CollisionWorld::GetVolumesInRadius(S_vector const&, float, unsigned int, '
    'std::vector<S_CollisionVolume*, std::allocator<S_CollisionVolume*> >&) const': ("0x006fcf30", "thiscall", "i"),
    'C_CameraModule::SetSpecialMode(int, S_vector4 const*, unsigned int)': ("0x0046cb20", "vt+0x44", "v"),
    'C_Human::OnProximity(C_Actor*, float, bool, bool)': ("0x005a83f0", "thiscall", "v"),
    'C_NetReplication::RemoveObject(C_NetObject*)': ("0x0073f900", "thiscall", "v"),
    # (__fastcall there: ECX the quantisation, EDX the span; RET 0xC.)
    'S_NetQuantization::Setup(S_vector4 const&, S_vector4 const&, S_vector4 const&, int)': ("0x0073dbb0", "fastcall", "v"),
    'C_NetObjectMessage::C_NetObjectMessage(int)': ("0x0073fb40", "thiscall", "v"),
    'C_Mine::OnSteppedOn(C_Actor*, int)': ("0x005fefb0", "thiscall", "v"),
    'C_Human::AddExperience(int)': ("0x005a9640", "thiscall", "v"),
    'C_Human::RequestLeaveVehicle()': ("0x005a97b0", "thiscall", "v"),
    'C_Human::GetRandomBonePos() const': ("0x005a3cc0", "thiscall", "p"),
    'C_Debris::SetupWheel(S_WheelDebrisParams const&)': ("0x005fdc00", "thiscall", "v"),
    'C_ItemDef::GetModel()': ("0x007dfbb0", "thiscall", "p"),
    'C_NetGame::GetLocalHuman()': ("0x00730830", "thiscall", "p"),
    'C_ItemsModule::GetItemDef(int) const': ("0x007df190", "thiscall", "p"),
    'C_CollisionWorld::RayTestWater(S_vector const&, S_vector const&, S_vector*, S_vector*, unsigned int) const':
        ("0x006fd170", "thiscall", "p"),
    'C_CollisionWorld::GetWaterHeightRange(float&, float&) const': ("0x006fddd0", "thiscall", "v"),
    # Wire cut part 1 (wc_diff.cpp).
    'C_CheckpointNetwork::JoinPoints(int, int)': ("0x0051f280", "thiscall", "b"),
    'C_PhysDoor::HideBrokenPart()': ("0x00408750", "thiscall", "v"),
    'C_NetMessage::WriteDirection(S_vector const&, int)': ("0x0073db30", "thiscall", "v"),
    'C_NetMessage::ReadDirection(S_vector&, int)': ("0x0073db70", "thiscall", "v"),
}
# Static members (mangled like members: no `this`, the port's cdecl).
STATIC_MEMBERS = {'C_HumanMovement::PlayDubbing(int, I3D_frame*, C_Human*, float, float)',
                  'C_HumanMovement::SetCameraUnderWater(bool)',
                  'ModuleManager::BroadcastLoadMissionData(bool)'}


def kind(t):
    t = t.strip()
    if t == "...":
        return "."
    if t in ("bool",):
        return "b"
    if t in ("float",):
        return "f"
    if t in ("char const*", "char*"):
        return "s"
    if t in ("S_vector const&", "S_vector4 const&"):
        return "v"
    if t == "S_matrix const&":
        return "m"
    if t == "S_vector":
        return "fff"                                    # (by value: three words)
    if t.startswith("std::vector<unsigned short"):
        return "o"                                      # (a vector the callee fills: each side's layout)
    if t == "S_HumanCommand const&":
        return "c"                                      # (logged by its fields)
    if t == "unsigned short":
        return "h"                                      # (the low half: the upper one is the caller's leftover)
    if t == "S_quat const&":
        return "q"
    if t.endswith("*") or t.endswith("&") or "(" in t:
        return "p"
    if t in ("int", "unsigned int", "long", "unsigned long", "unsigned char", "char", "short", "unsigned short") or \
            t.startswith("E_"):
        return "i"
    sys.exit("gen_cmd_calls: no kind for the type %r" % t)


def params(plain):
    inner = plain[plain.index("(") + 1:plain.rindex(")")]
    out, depth, cur = [], 0, ""
    for ch in inner:
        if ch in "(<":
            depth += 1
        elif ch in ")>":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [p.strip() for p in out]


def engine_slots():
    """Every I3DMETHOD of i3d.h and of igraph.h's IGraph: (class, base, offset, name, kinds, answer)."""
    text = open(os.path.join(SRC, "ls3d", "i3d.h"), encoding="latin-1").read()
    graph = open(os.path.join(SRC, "ls3d", "igraph.h"), encoding="latin-1").read()
    for cls in ("class IGraph {", "class IImage {", "class ISND_driver {", "class ISND_stream {"):
        text += "\n" + graph[graph.index(cls):graph.index("\n};", graph.index(cls)) + 3]
    slots, bases = [], {}
    cls = None
    lines = text.split("\n")
    i = 0
    while i < len(lines):
        line = lines[i]
        m = re.match(r"class (\w+)(?: : public (\w+))? \{", line)
        if m:
            cls = m.group(1)
            bases[cls] = m.group(2) or ""
        if "I3DMETHOD(" in line and cls:
            full = line
            while ") = 0;" not in full:
                i += 1
                full += " " + lines[i].strip()
            m = re.search(r"I3DMETHOD\(([^,]+), (\w+)\)\((.*?)\) = 0;\s*// (0x[0-9A-Fa-f]+)", full)
            if not m:
                sys.exit("gen_cmd_calls: unparsed: %s" % full)
            ret, name, plist, off = m.groups()
            ks = ""
            for p in [x.strip() for x in plist.split(",") if x.strip()]:
                p = re.sub(r"\s*=.*$", "", p)
                named = re.match(r"(.*?[\s*&])\s*(\w+)$", p)
                if named and named.group(1).strip():
                    p = named.group(1)                      # (the parameter's name dropped)
                p = re.sub(r"\s+", " ", p.replace("const ", "")).replace(" *", "*").replace(" &", "&").strip()
                if p.startswith("PI3D"):
                    p += "*"
                if p == "char*":
                    ks += "s"
                elif p in ("S_vector&",):
                    ks += "v"
                elif p in ("S_matrix&",):
                    ks += "m"
                elif p in ("S_quat&",):
                    ks += "q"
                elif p.endswith("*") or p.endswith("&"):
                    ks += "p"
                elif p == "bool":
                    ks += "b"
                elif p == "float":
                    ks += "f"
                elif p == "void":
                    pass
                else:
                    ks += "i"
            r = ret.strip()
            rk = "v" if r == "void" else "b" if r == "bool" else "f" if r == "float" else \
                "p" if r.endswith("*") or r.startswith("PI3D") else "i"
            slots.append((cls, int(off, 16), name, ks, rk))
        i += 1
    return slots, bases


# The tests: prefix -> (build script, executable, what the generated files' first line calls the calls).
TESTS = {"cmd": ("build_cmd.bat", "cmd_diff", "the game command test's logged calls"),
         "mod": ("build_mod.bat", "mod_diff", "the script module test's logged calls"),
         "cam": ("build_cam.bat", "cam_diff", "the camera module test's logged calls"),
         "ml": ("build_ml.bat", "ml_diff", "the mission loader test's logged calls"),
         "jk": ("build_jk.bat", "jk_diff", "the Junkers test's logged calls"),
         "aa": ("build_aa.bat", "aa_diff", "the air attack test's logged calls"),
         "hf": ("build_hf.bat", "hf_diff", "the heavy fire support test's logged calls"),
         "sb": ("build_sb.bat", "sb_diff", "the submarine test's logged calls"),
         "tr": ("build_tr.bat", "tr_diff", "the train test's logged calls"),
         "sw": ("build_sw.bat", "sw_diff", "the seat weapon test's logged calls"),
         "st": ("build_st.bat", "st_diff", "the static weapon test's logged calls"),
         "sg": ("build_sg.bat", "sg_diff", "the sight test's logged calls"),
         "tk": ("build_tk.bat", "tk_diff", "the track test's logged calls"),
         "mn": ("build_mn.bat", "mn_diff", "the mine test's logged calls"),
         "ld": ("build_ld.bat", "ld_diff", "the ladder test's logged calls"),
         "ep": ("build_ep.bat", "ep_diff", "the explosive place test's logged calls"),
         "br": ("build_br.bat", "br_diff", "the barrel test's logged calls"),
         "fs": ("build_fs.bat", "fs_diff", "the fish test's logged calls"),
         "bk": ("build_bk.bat", "bk_diff", "the bike test's logged calls"),
         "dr": ("build_dr.bat", "dr_diff", "the door test's logged calls"),
         "su": ("build_su.bat", "su_diff", "the supply box test's logged calls"),
         "fm": ("build_fm.bat", "fm_diff", "the formation test's logged calls"),
         "cn": ("build_cn.bat", "cn_diff", "the checkpoint network test's logged calls"),
         "cs": ("build_cs.bat", "cs_diff", "the checkpoint search test's logged calls"),
         "rb": ("build_rb.bat", "rb_diff", "the rigid body test's logged calls"),
         "vh": ("build_vh.bat", "vh_diff", "the vehicle test's logged calls"),
         "cr": ("build_cr.bat", "cr_diff", "the car test's logged calls"),
         "an": ("build_an.bat", "an_diff", "the animation actor test's logged calls"),
         "it": ("build_it.bat", "it_diff", "the item actor test's logged calls"),
         "sp": ("build_sp.bat", "sp_diff", "the spawn point test's logged calls"),
         "mz": ("build_mz.bat", "mz_diff", "the MP zone test's logged calls"),
         "pk": ("build_pk.bat", "pk_diff", "the pike test's logged calls"),
         "fg": ("build_fg.bat", "fg_diff", "the fowl generator test's logged calls"),
         "tx": ("build_tx.bat", "tx_diff", "the TS explosion test's logged calls"),
         "dp": ("build_dp.bat", "dp_diff", "the document place test's logged calls"),
         "sx": ("build_sx.bat", "sx_diff", "the switch test's logged calls"),
         "ro": ("build_ro.bat", "ro_diff", "the radio test's logged calls"),
         "wc": ("build_wc.bat", "wc_diff", "the wire cut test's logged calls"),
         "ck": ("build_ck.bat", "ck_diff", "the clock test's logged calls"),
         "pp": ("build_pp.bat", "pp_diff", "the photo place test's logged calls"),
         "de": ("build_de.bat", "de_diff", "the debris test's logged calls"),
         "nl": ("build_nl.bat", "nl_diff", "the null actor test's logged calls"),
         "bd": ("build_bd.bat", "bd_diff", "the birds test's logged calls"),
         "pt": ("build_pt.bat", "pt_diff", "the path points test's logged calls"),
         "ew": ("build_ew.bat", "ew_diff", "the explosion wave test's logged calls"),
         "pl": ("build_pl.bat", "pl_diff", "the periodic links test's logged calls"),
         "rt": ("build_rt.bat", "rt_diff", "the melee tracker route test's logged calls"),
         "va": ("build_va.bat", "va_diff", "the vertex animation test's logged calls"),
         "sm": ("build_sm.bat", "sm_diff", "the surface marks test's logged calls"),
         "vo": ("build_vo.bat", "vo_diff", "the volumetrics test's logged calls"),
         "dc": ("build_dc.bat", "dc_diff", "the decorators test's logged calls"),
         "px": ("build_px.bat", "px_diff", "the particles test's logged calls"),
         "ge": ("build_ge.bat", "ge_diff", "the graphic effects test's logged calls"),
         "ce": ("build_ce.bat", "ce_diff", "the car effects test's logged calls"),
         "sd": ("build_sd.bat", "sd_diff", "the sound module test's logged calls"),
         "sl": ("build_sl.bat", "sl_diff", "the speech slot test's logged calls"),
         "vr": ("build_vr.bat", "vr_diff", "the versions test's logged calls"),
         "ga": ("build_ga.bat", "ga_diff", "the application test's logged calls"),
         "sh": ("build_sh.bat", "sh_diff", "the shots test's logged calls")}


def main():
    env = dict(os.environ, PATH=MINGW + os.pathsep + os.environ["PATH"])
    prefix = sys.argv[1] if len(sys.argv) > 1 else "cmd"
    if prefix not in TESTS:
        sys.exit("gen_cmd_calls: the test is cmd, mod, cam or ml")
    bat_name, exe, what = TESTS[prefix]
    bat = open(os.path.join(HERE, bat_name), encoding="latin-1").read()
    m = re.search(r"^g\+\+ (.*%s\.exe.*)$" % exe, bat, re.M)
    if not m:
        sys.exit("gen_cmd_calls: no g++ line in " + bat_name)
    line = m.group(1).replace("%SRC%", r"..\..\..\src").replace(" %s_calls.s" % prefix, "")
    tmp = os.environ.get("TEMP", HERE)
    probe = '-o "%s"' % os.path.join(tmp, prefix + "_probe.exe")
    line = re.sub(r'-o "[^"]*"', lambda _: probe, line)
    line = line.replace(" 2>&1", "") + " -Wl,--no-demangle"
    p = subprocess.run("g++ " + line, cwd=HERE, env=env, shell=True, capture_output=True, text=True)
    names = sorted(set(re.findall(r"undefined reference to `([^']+)'", p.stdout + p.stderr)) - {"_CmdCallEntry"})
    if not names:
        print(p.stdout + p.stderr)
        sys.exit("gen_cmd_calls: no undefined references (nothing to write, or another error above)")
    demangled = subprocess.run(["c++filt"], input="\n".join(names), env=env, capture_output=True, text=True,
                               shell=True).stdout.splitlines()
    calls, variables, unknown = [], [], []
    for name, plain in zip(names, demangled):
        if plain.startswith("_") and "(" not in plain:
            key = plain[1:]                              # (a C name: its underscore)
            if key in ORIG:
                calls.append((name, key, ORIG[key], "", "cdecl"))
            else:
                variables.append((name, plain))
            continue
        if "(" not in plain or plain.startswith(("vtable for", "typeinfo")):
            variables.append((name, plain))
            continue
        key = re.sub(r"@\d+$", "", plain)
        if key not in ORIG:
            unknown.append(key)
            continue
        ks = "".join(kind(t) for t in params(key) if t != "void")
        member = name.startswith("__ZN") and key not in STATIC_MEMBERS
        stdcall = re.search(r"@(\d+)$", name)
        if "." in ks:
            conv = "cdecl_this" if member else "cdecl"
        elif stdcall:
            conv = "stdcall_this" if member else "stdcall"
        else:
            conv = "thiscall" if member else "cdecl"
        if member:
            ks = "p" + ks
        calls.append((name, key, ORIG[key], ks, conv))
    if unknown:
        sys.exit("gen_cmd_calls: not in the table (add them to ORIG):\n  " + "\n  ".join(unknown))
    # A call reached only through the original's side (none on the port's: a vtable slot, RandFloat's import). (Not
    # the rest of the table: a function the port links in this test, the script module's in mod's, runs on both sides.)
    known = {c[1] for c in calls}
    extra = [k for k in ORIG if k not in known and ORIG[k][0] and (ORIG[k][1].startswith("vt+") or k == "RandFloat")]
    # (Not an overload of a slot a known call has: SetSpecialMode's three; the known one keeps the slot.)
    taken = {(k.split("::")[0], ORIG[k][1]) for k in known if ORIG[k][1].startswith("vt+")}
    extra = [k for k in extra if (k.split("::")[0], ORIG[k][1]) not in taken]

    s = ["# %s_calls.s: GENERATED by gen_cmd_calls.py (%s); do not edit by hand." % (prefix, what), "",
         "\t.text", "\t.globl\t_CmdCallEntry",
         "# [ESP] side (0 the port, 1 the original), [ESP+4] the call's index, [ESP+8] the return address, then the",
         "# arguments. CmdCall (C++) gets the saved registers (PUSHAD's block) and sets g_cmdPop (the bytes the callee",
         "# pops) and g_cmdFloat (an answer in ST0).",
         "_CmdCallEntry:", "\tpushal", "\tpushl\t%esp", "\tcall\t_CmdCall", "\taddl\t$4, %esp",
         "\tmovl\t%eax, 28(%esp)", "\tmovl\t%edx, 20(%esp)", "\tpopal",
         "\tcmpl\t$0, _g_cmdFloat", "\tje\t1f", "\tflds\t_g_cmdFloatValue", "1:",
         "\tmovl\t%eax, _g_cmdSaveEax", "\tmovl\t8(%esp), %eax", "\tmovl\t%eax, _g_cmdSaveRet",
         "\taddl\t$12, %esp", "\taddl\t_g_cmdPop, %esp", "\tpushl\t_g_cmdSaveRet", "\tmovl\t_g_cmdSaveEax, %eax",
         "\tret", ""]
    inc = ["// %s_calls.inc: GENERATED by gen_cmd_calls.py (%s); do not edit by hand." % (prefix, what),
           "// name, the original's address (0: none), its convention, the port's convention, argument kinds, answer kind;",
           "// the original's vtable offset (-1: called directly).",
           "const S_CallDef CALLS[] = {"]
    all_calls = calls + [(None, k, ORIG[k], None, None) for k in extra]
    for i, (name, key, (addr, oconv, ret), ks, pconv) in enumerate(all_calls):
        vt = -1
        if oconv.startswith("vt+"):
            vt = int(oconv[3:], 16)
            oconv = "thiscall"
        if ks is None:
            ks = "p" if "::" in key else ""
            if key == "RandFloat":
                ks = ""
            pconv = "none"
        if key.startswith("ReadConsoleToken("):
            ks = "ppps"                                 # (the word is the callee's to fill: undefined on entry)
        inc.append('    {"%s", %s, "%s", "%s", "%s", \'%s\', %d},' % (key.replace('"', "'"), addr or "0", oconv, pconv, ks,
                                                                     ret, vt))
        if name:
            s += ["# " + key, "\t.globl\t%s" % name, "%s:" % name, "\tpushl\t$%d" % i, "\tpushl\t$0",
                  "\tjmp\t_CmdCallEntry", ""]
    inc.append("};")
    for name, plain in variables:
        s += ["# " + plain, "\t.bss", "\t.align\t16", "\t.globl\t%s" % name, "%s:" % name, "\t.space\t65536", "\t.text", ""]
    slots, bases = engine_slots()
    inc.append("// The engine's virtual slots (i3d.h): class, base, offset, name, argument kinds (after `this`), answer kind.")
    inc.append("const S_SlotDef ENGINE_SLOTS[] = {")
    for cls, off, name, ks, rk in slots:
        inc.append('    {"%s", "%s", 0x%02X, "%s", "%s", \'%s\'},' % (cls, bases.get(cls, ""), off, name, ks, rk))
    inc.append("};")
    inc.append("// The engine's classes and their bases.")
    inc.append("const char *const ENGINE_CLASSES[][2] = {")
    for cls in sorted(bases):
        inc.append('    {"%s", "%s"},' % (cls, bases[cls]))
    inc.append("};")
    open(os.path.join(HERE, prefix + "_calls.s"), "w", newline="\r\n").write("\n".join(s) + "\n")
    open(os.path.join(HERE, prefix + "_calls.inc"), "w", newline="\r\n").write("\n".join(inc) + "\n")
    print("gen_cmd_calls: %d calls (%d the original's alone), %d variables, %d engine slots" %
          (len(all_calls), len(extra), len(variables), len(slots)))


main()
