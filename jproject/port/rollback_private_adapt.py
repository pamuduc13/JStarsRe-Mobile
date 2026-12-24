"""Attach private battle-time adapters after generating the pinned runtime sources."""
import hashlib
import json
from pathlib import Path


def prepare(core, out):
    source = Path(__file__).resolve().parent
    module = out / 'module.cpp'
    original = module.read_text(encoding='utf-8')
    anchor = '                JStarsRollbackWorkerHooks::Prepare(base_virtual_addr,base_size);'
    if original.count(anchor) != 1:
        raise ValueError('private scheduler requires the pinned module initialization site')
    standard_input = '''                if (JStarsNetworkInput::connection_online)
                    JStarsRollback::NativeBattleInput::PrepareLockstep(base_virtual_addr,base_size);
'''
    if original.count(standard_input) != 1:
        raise ValueError('private command reader requires the pinned public input installation site')
    original = original.replace(standard_input, '')
    standard_driver = '''                if (JStarsNetworkInput::connection_online)
                    JStarsTraining::Live::around_native_battle_driver = &JStarsRollback::NativeBattleInput::RunLockstep;
'''
    if original.count(standard_driver) != 1:
        raise ValueError('private rollback requires the pinned public battle driver installation site')
    original = original.replace(standard_driver, '')
    training = '                JStarsTraining::Live::Prepare(base_virtual_addr,base_size,JStarsMotionProbe::fast_r2_animations);'
    if original.count(training) != 1:
        raise ValueError('private frame capture requires the pinned battle driver installation site')
    original = original.replace(training,
        '                JStarsRollback::LiveFrameCapture::Configure(base_virtual_addr,base_size);\n'
        '                JStarsRollback::LiveHosted::ConfigureDriver();\n'
        '                // Private rollback owns the synchronized reader and trailing steering bytes.\n'
        '                if (JStarsOnlineCompat::enabled && JStarsGameplay::native_battle && !JStarsLatency::enabled.load())\n'
        '                    JStarsBattleCamera::enabled = false;\n' + training)
    voice = '''                if (JStarsTag::preview_enabled) {
                    JStarsVoicePool::Prepare(base_virtual_addr,base_size,JStarsTraining::Live::gate);
                }'''
    if original.count(voice) != 1:
        raise ValueError('private battle audio requires the pinned voice-pool initialization site')
    original = original.replace(voice, '''                const bool live_rollback_audio = JStarsRollback::LiveFrameCapture::live_requested &&
                    JStarsRollback::LiveFrameCapture::image == base_virtual_addr;
                if (JStarsTag::preview_enabled || live_rollback_audio) {
                    JStarsVoicePool::Prepare(base_virtual_addr,base_size,JStarsTraining::Live::gate);
                }
                if (live_rollback_audio) {
                    JStarsRollback::LiveOutput::NativeAudio::Prepare(base_virtual_addr,base_size,
                        JStarsTraining::Live::tag_voice_stop_hook.Size()!=0);
                }''')
    commands = (source / 'rollback_hosted_commands.hpp').as_posix()
    audio = (source / 'rollback_live_audio.hpp').as_posix()
    # Add the private steering space after the shared hosted estimate thunks.
    allocation = '    const size_t mapped_trampolines = TrampolineSize + (hosted_math ? JStarsRollback::Reciprocal::CodeSize : 0);'
    if original.count(allocation) != 1:
        raise ValueError('private steering requires the hosted estimate mapping')
    original = original.replace(allocation, '''    // Keep the guest code mapping aligned for both PS4 pages and Windows reservations.
    constexpr size_t steering_mapping_size = (JStarsRollback::TagSteering::CodeSize + 0xffffu) & ~size_t(0xffffu);
    const size_t mapped_trampolines = TrampolineSize + (hosted_math ?
        JStarsRollback::Reciprocal::CodeSize + steering_mapping_size : 0);
'''.rstrip())
    result = f'#include "{commands}"\n#include "{audio}"\n' + original.replace(anchor, anchor + '''
                if(JStarsOnlineCompat::enabled && JStarsGameplay::native_battle && !JStarsLatency::enabled.load()){
                    JStarsRollback::HostedCommands::Prepare(base_virtual_addr,base_size,
                        reinterpret_cast<void*>(trampoline_vaddr+TrampolineSize+JStarsRollback::Reciprocal::CodeSize));
                }''')
    result = result.replace(anchor, anchor +
        '\n                JStarsRollback::LiveFrameCapture::PrepareWorldWriters(base_virtual_addr,base_size);')
    module.write_text(result, encoding='utf-8')
    path = out / 'adapters.json'
    receipt = json.loads(path.read_text(encoding='utf-8'))
    receipt[module.name]['adapted_sha256'] = hashlib.sha256(result.encode()).hexdigest()
    pad = out / 'pad.cpp'
    pad_source = pad.read_text(encoding='utf-8')
    rumble = '        controller.SetVibration(pParam->smallMotor, pParam->largeMotor);'
    if pad_source.count(rumble) != 1:
        raise ValueError('private battle vibration requires the pinned Pad output site')
    output = (source / 'rollback_live_output.hpp').as_posix()
    pad_source = f'#include "{output}"\n' + pad_source.replace(rumble, '''        using JStarsRollback::LiveOutput::Intent;
        using JStarsRollback::LiveOutput::Journal;
        static const auto emit = [](const Intent& event) noexcept {
            // Native Pad handles are allocated monotonically. Closing a
            // handle before confirmation makes this dispatch a no-op.
            const OrbisPadVibrationParam params{static_cast<u8>(event.arguments[2]),
                                                static_cast<u8>(event.arguments[1])};
            scePadSetVibration(event.arguments[0], &params);
        };
        if (!Journal::Record({emit, 0, {handle, pParam->smallMotor, pParam->largeMotor, 0}}))
            controller.SetVibration(pParam->smallMotor, pParam->largeMotor);''')
    pad.write_text(pad_source, encoding='utf-8')
    receipt[pad.name]['adapted_sha256'] = hashlib.sha256(pad_source.encode()).hexdigest()
    relative = 'src/core/net/guest_net.cpp'
    network = (core / relative).read_text(encoding='utf-8')
    anchor = 'void SetP2PTransport(int family, std::shared_ptr<P2P::Transport> transport) {'
    if network.count(anchor) != 1 or network.count('return g_p2p_transports[family == AF_INET6 ? 1 : 0];') != 1:
        raise ValueError('private battle transport registry differs from the pinned core')
    adapted = network.replace(anchor, '''std::shared_ptr<P2P::Transport> RollbackRoomTransport() {
    return P2PTransportFor(AF_INET);
}

''' + anchor)
    (out / 'guest_net.cpp').write_text(adapted, encoding='utf-8')
    receipt['guest_net.cpp'] = dict(source=relative, original_sha256=hashlib.sha256(network.encode()).hexdigest(),
                                    adapted_sha256=hashlib.sha256(adapted.encode()).hexdigest())
    path.write_text(json.dumps(receipt, indent=2), encoding='utf-8')
