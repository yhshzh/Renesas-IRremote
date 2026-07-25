import json
from pathlib import Path
import subprocess
import sys


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit("usage: verify_ha_discovery.py <host-test-exe>")

    completed = subprocess.run(
        [sys.argv[1]],
        check=True,
        capture_output=True,
        text=True,
        encoding="utf-8",
    )
    lines = completed.stdout.splitlines()
    assert "DISCOVERY_PREEMPT\t0" in lines
    sliced = next(line for line in lines if line.startswith("DISCOVERY_SLICED\t")).split("\t")
    assert sliced[1] == "1", sliced
    assert 1 <= int(sliced[2]) < 200, sliced
    assert sliced[3] == "1", sliced
    success = next(line for line in lines if line.startswith("SUCCESS\t")).split("\t")
    assert success[1:] == ["1", "1", "1", "188", "72", "9"], success
    assert "RETRY_FIRST\t0" in lines
    assert "RETRY_SECOND\t1" in lines
    assert "PREEMPT\t0\t1\tra4m2_ir/84ffc3c2/learn/state" in lines
    assert "GENERIC_FAST\t1\t1\tra4m2_ir/84ffc3c2/device/last_action/state\t主页" in lines
    assert "GENERIC_RENAME\t6\t2" in lines
    assert "GENERIC_TO_AIRCON\t4\t1\t1\t1\t1\t1\t1" in lines
    assert "AIRCON_TO_GENERIC\t4\t1\t1\t1\t1\t1" in lines
    assert "SLOT_DELTA\t1\tra4m2_ir/84ffc3c2/profile/active_slot/state\t槽位9" in lines
    assert (
        "SLOT_PROTOCOL_DELTA\t1\t"
        "ra4m2_ir/84ffc3c2/profile/slot/10/protocol/state\t电视-已学习"
    ) in lines
    assert "RECONNECT_FULL\t1\t330\t188\t72\t1\t1\t1" in lines
    assert "GENERIC_RETRY_FIRST\t0" in lines
    assert "GENERIC_RETRY_SECOND\t1\tra4m2_ir/84ffc3c2/device/last_action/state" in lines

    ac_cases = [line.split("\t") for line in lines if line.startswith("AC_CASE\t")]
    assert len(ac_cases) == 49, len(ac_cases)
    assert len({case[1] for case in ac_cases}) == len(ac_cases)
    for case in ac_cases:
        assert case[2:6] == ["1", "1", "1", "1"], case
        assert case[6] == case[7], case
        assert case[8:11] == ["1", "1", "1"], case
        assert int(case[11]) <= 6, case
    repeated_temperature = next(case for case in ac_cases if case[1] == "temperature_repeat")
    assert repeated_temperature[11] == "1", repeated_temperature
    ac_multi = next(line for line in lines if line.startswith("AC_MULTI\t")).split("\t")
    assert ac_multi[1:] == ["1", "1", "1", "1", "1", "1", "1"], ac_multi

    records = []
    removed_topics = set()
    for line in lines:
        if line.startswith("REMOVED\t"):
            _, topic, _ = line.split("\t", 2)
            removed_topics.add(topic)
            continue
        if not line.startswith("DISCOVERY\t"):
            continue
        _, topic, payload = line.split("\t", 2)
        records.append((topic, json.loads(payload)))

    assert len(records) == 72
    topics = {topic for topic, _ in records}
    assert len(topics) == 72

    commands = [
        "power",
        "mute",
        "volume_up",
        "volume_down",
        "channel_up",
        "channel_down",
        "up",
        "down",
        "ok",
        "back",
        "button_11",
        "button_12",
        "button_13",
        "button_14",
        "button_15",
        "button_16",
        "button_17",
        "button_18",
        "button_19",
        "button_20",
        "button_21",
        "button_22",
        "button_23",
        "button_24",
        "button_25",
        "button_26",
        "button_27",
        "button_28",
        "button_29",
        "button_30",
    ]
    object_prefix = "ra4m2_ir_84ffc3c2_ac1"
    base_topic = "ra4m2_ir/84ffc3c2"
    subscriptions = {line.split("\t", 1)[1] for line in lines if line.startswith("SUB\t")}
    assert subscriptions == {
        f"{base_topic}/ac/1/+/set",
        f"{base_topic}/learn/set",
        f"{base_topic}/+/+/set",
        f"{base_topic}/profile/slot/+/learn/set",
        f"{base_topic}/device/button/learn_new",
        f"{base_topic}/device/button/+/name/set",
        f"{base_topic}/device/button/+/send",
        f"{base_topic}/device/command/+/send",
        f"{base_topic}/device/command/+/learn",
    }
    for command in commands:
        send_topic = f"homeassistant/button/{object_prefix}_device_{command}/config"
        learn_topic = f"homeassistant/button/{object_prefix}_device_learn_{command}/config"
        assert send_topic in removed_topics
        assert learn_topic in removed_topics

    device_name_topic = f"homeassistant/text/{object_prefix}_device_name/config"
    learn_new_topic = f"homeassistant/button/{object_prefix}_device_learn_new/config"
    assert device_name_topic in topics
    assert learn_new_topic in topics

    records_by_topic = dict(records)
    active_slot_topic = f"homeassistant/select/{object_prefix}_active_slot/config"
    assert records_by_topic[active_slot_topic]["options"] == [f"槽位{index}" for index in range(1, 21)]
    device_type_topic = f"homeassistant/select/{object_prefix}_device_type/config"
    assert records_by_topic[device_type_topic]["options"] == ["空调", "电视", "机顶盒", "音响", "风扇", "其他"]
    device_name = records_by_topic[device_name_topic]
    assert device_name["command_topic"] == f"{base_topic}/device/name/set"
    assert device_name["state_topic"] == f"{base_topic}/device/name/state"
    last_action_topic = f"homeassistant/sensor/{object_prefix}_device_last_action/config"
    assert records_by_topic[last_action_topic]["state_topic"] == f"{base_topic}/device/last_action/state"

    for index, name in ((1, "开关"), (3, "主页")):
        send_topic = f"homeassistant/button/{object_prefix}_device_button_{index}/config"
        name_topic = f"homeassistant/text/{object_prefix}_device_button_{index}_name/config"
        assert records_by_topic[send_topic]["name"] == name
        assert records_by_topic[send_topic]["command_topic"] == f"{base_topic}/device/button/{index}/send"
        assert records_by_topic[name_topic]["command_topic"] == f"{base_topic}/device/button/{index}/name/set"
        assert records_by_topic[name_topic]["state_topic"] == f"{base_topic}/device/button/{index}/name/state"

    for index in (2, *range(4, 31)):
        assert f"homeassistant/button/{object_prefix}_device_button_{index}/config" in removed_topics
        assert f"homeassistant/text/{object_prefix}_device_button_{index}_name/config" in removed_topics

    for _, payload in records:
        assert payload["availability_topic"] == f"{base_topic}/status"
        assert payload["device"]["identifiers"] == ["ra4m2_ir_84ffc3c2"]
        assert payload["unique_id"]
        assert payload["object_id"]

    repository = Path(__file__).resolve().parent.parent
    dashboard = (repository / "home_assistant" / "ra4m2_ir_living_room_dashboard_zh.yaml").read_text(
        encoding="utf-8"
    )
    assert "SHORT_ID" not in dashboard
    assert f"text.{object_prefix}_device_name" in dashboard
    assert f"button.{object_prefix}_device_learn_new" in dashboard
    assert f"sensor.{object_prefix}_device_last_action" in dashboard
    for index in range(1, 21):
        assert f"sensor.{object_prefix}_slot_{index}_protocol" in dashboard
        assert f"button.{object_prefix}_learn_slot_{index}" in dashboard
    for index in range(1, 31):
        assert f"button.{object_prefix}_device_button_{index}" in dashboard
        assert f"text.{object_prefix}_device_button_{index}_name" in dashboard

    aircon_source = (repository / "src" / "app" / "aircon_ir_service.cpp").read_text(
        encoding="utf-8"
    )
    apply_body = aircon_source.split("bool AirconIrService::apply_state_json", 1)[1].split(
        "bool AirconIrService::restore_state_json", 1
    )[0]
    assert apply_body.count("send_current_state(") == 1
    assert "rollback_state" in apply_body
    assert "current_state_ = next_state" in apply_body

    bridge_source = (repository / "src" / "app" / "home_assistant_bridge.cpp").read_text(
        encoding="utf-8"
    )
    assert "char value[160]" not in bridge_source
    assert "char *const value = g_ha_scratch.state_json" in bridge_source

    controller_source = (repository / "src" / "app" / "remote_controller.cpp").read_text(
        encoding="utf-8"
    )
    local_actions = controller_source.split("void RemoteController::handle_local_action", 1)[1].split(
        "bool RemoteController::configure_active_slot", 1
    )[0]
    for action in (
        "PowerToggle", "TempUp", "TempDown", "ModeNext", "FanNext",
        "SwingVNext", "SwingHNext", "TurboToggle", "QuietToggle",
        "EconoToggle", "LightToggle", "FilterToggle", "CleanToggle",
        "BeepToggle", "IFeelToggle",
    ):
        assert f"LocalUiAction::{action}" in local_actions
    assert "ir_.apply_state_json" not in local_actions
    assert local_actions.count("apply_local_ac_command(command, notice)") == 7

    select_slot = controller_source.split("void RemoteController::select_profile_slot", 1)[1].split(
        "void RemoteController::start_learning_on_slot", 1
    )[0]
    assert "ha_slot_state_dirty_ = true" in select_slot
    assert "ha_generic_state_dirty_ = true" in select_slot

    print(
        "HA realtime sync verified: sliced Discovery, delta slot/device state, all AC controls, "
        "single IR send, dynamic entities and retry passed"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
