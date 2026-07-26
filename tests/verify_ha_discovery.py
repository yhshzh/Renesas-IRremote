import json
from pathlib import Path
import subprocess
import sys

import yaml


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
    assert success[1:] == ["1", "1", "1", "189", "73", "9"], success
    assert "RETRY_FIRST\t0" in lines
    assert "RETRY_SECOND\t1" in lines
    assert "PREEMPT\t0\t1\tra4m2_ir/84ffc3c2/learn/state" in lines
    assert "GENERIC_FAST\t1\t1\tra4m2_ir/84ffc3c2/device/last_action/state\t主页" in lines
    assert "GENERIC_RENAME\t6\t2" in lines
    assert "GENERIC_TO_AIRCON\t4\t1\t1\t1\t1\t1\t1" in lines
    assert "AIRCON_TO_GENERIC\t4\t1\t1\t1\t1\t1" in lines
    assert "SLOT_TYPE_GENERIC\t1" in lines
    assert "SLOT_DELTA\t2\tra4m2_ir/84ffc3c2/profile/active_slot/state\t槽位9" in lines
    assert (
        "SLOT_PROTOCOL_DELTA\t1\t"
        "ra4m2_ir/84ffc3c2/profile/slot/10/protocol/state\t电视-已学习"
    ) in lines
    assert "RECONNECT_FULL\t1\t333\t189\t73\t1\t1\t1\t1" in lines
    assert "GENERIC_RETRY_FIRST\t0" in lines
    assert "GENERIC_RETRY_SECOND\t1\tra4m2_ir/84ffc3c2/device/last_action/state" in lines
    assert "META_DEFERRED\t1\t1\t1" in lines

    ac_cases = [line.split("\t") for line in lines if line.startswith("AC_CASE\t")]
    assert len(ac_cases) == 49, len(ac_cases)
    assert len({case[1] for case in ac_cases}) == len(ac_cases)
    for case in ac_cases:
        assert case[2:6] == ["1", "1", "1", "1"], case
        assert case[6:8] == ["0", "0"], case
        assert case[9:11] == ["1", "1"], case
        assert int(case[11]) <= 4, case
        if case[1] in {"temperature_repeat", "fan_auto"}:
            assert case[8] == "0" and case[11] == "0", case
        else:
            assert case[8] == "1" and int(case[11]) > 0, case
    ac_multi = next(line for line in lines if line.startswith("AC_MULTI\t")).split("\t")
    assert ac_multi[1:] == ["1", "1", "1", "1", "1", "1", "1"], ac_multi
    ac_burst = next(line for line in lines if line.startswith("AC_BURST\t")).split("\t")
    assert ac_burst[1:] == ["1", "1", "6", "1", "1"], ac_burst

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

    assert len(records) == 73
    topics = {topic for topic, _ in records}
    assert len(topics) == 73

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
    active_slot_type_topic = f"homeassistant/sensor/{object_prefix}_active_slot_type/config"
    assert records_by_topic[active_slot_type_topic]["state_topic"] == f"{base_topic}/profile/active_type/state"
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
    dashboard_data = yaml.safe_load(dashboard)
    assert len(dashboard_data["views"]) == 1
    assert dashboard_data["views"][0]["title"] == "红外遥控"
    remote_cards = [
        card["card"]
        for card in dashboard_data["views"][0]["cards"]
        if card.get("card", {}).get("type") == "custom:universal-remote-card"
    ]
    assert len(remote_cards) == 1
    remote_card = remote_cards[0]
    assert "title" not in remote_card
    assert remote_card["platform"] == "Generic Remote"
    remote_styles = remote_card["styles"]
    assert "justify-content: center;" in remote_styles
    assert "flex: 0 0 52px;" in remote_styles
    assert "min-width: 52px;" in remote_styles
    assert "max-width: 52px;" in remote_styles

    def row_action_names(value):
        if isinstance(value, str):
            return [value]
        if isinstance(value, list):
            return [name for item in value for name in row_action_names(item)]
        return []

    row_actions = row_action_names(remote_card["rows"])
    custom_action_names = [action["name"] for action in remote_card["custom_actions"]]
    assert all((row == ["circlepad"]) or (len(row) == 3) for row in remote_card["rows"])
    assert row_actions == [
        "tv",
        "power",
        "home",
        "menu",
        "info",
        "back",
        "stop",
        "rewind",
        "play_pause",
        "fast_forward",
        "circlepad",
        "volume_down",
        "volume_mute",
        "volume_up",
        "channel_down",
        "channel_up",
        "n1",
        "n2",
        "n3",
        "n4",
        "n5",
        "n6",
        "n7",
        "n8",
        "n9",
        "n0",
    ]
    # The only composite element is the five-key circlepad.
    assert len(row_actions) + 4 == 30
    assert len(custom_action_names) == 26
    assert set(custom_action_names) == set(row_actions)
    assert {f"n{number}" for number in range(10)}.issubset(custom_action_names)
    assert {"red", "green", "yellow", "blue"}.isdisjoint(row_actions)
    custom_actions_by_name = {
        action["name"]: action for action in remote_card["custom_actions"]
    }
    digit_slots = {**{f"n{number}": number + 20 for number in range(1, 10)}, "n0": 30}
    for name, slot in digit_slots.items():
        action = custom_actions_by_name[name]
        assert action["tap_action"]["data"]["topic"] == (
            f"{base_topic}/device/command/button_{slot}/send"
        )
        assert action["hold_action"]["data"]["topic"] == (
            f"{base_topic}/device/command/button_{slot}/learn"
        )
    assert "SHORT_ID" not in dashboard
    assert f"text.{object_prefix}_device_name" in dashboard
    assert f"button.{object_prefix}_device_learn_new" in dashboard
    assert f"sensor.{object_prefix}_device_last_action" in dashboard
    assert "type: custom:universal-remote-card" in dashboard
    assert "autofill_entity_id: false" in dashboard
    assert f"entity: select.{object_prefix}_device_type" in dashboard
    assert f"entity: sensor.{object_prefix}_active_slot_type" in dashboard
    device_type_selector = f"entity: select.{object_prefix}_device_type"
    assert dashboard.count(device_type_selector) == 2
    remote_card_pos = dashboard.index("type: custom:universal-remote-card")
    slot_overview_pos = dashboard.index("title: 槽位总览")
    readonly_type_pos = dashboard.index(device_type_selector)
    editable_type_pos = dashboard.index(device_type_selector, readonly_type_pos + 1)
    assert remote_card_pos < readonly_type_pos < slot_overview_pos < editable_type_pos
    readonly_type_card = dashboard[readonly_type_pos:readonly_type_pos + 300]
    assert "show_state: true" in readonly_type_card
    assert readonly_type_card.count("action: none") == 2
    active_slot_row = f"entity: select.{object_prefix}_active_slot\n"
    assert dashboard.count(active_slot_row) == 2
    active_slot_row_pos = dashboard.index(active_slot_row, slot_overview_pos)
    assert "tap_action:\n              action: none" in dashboard[
        active_slot_row_pos:active_slot_row_pos + 240
    ]
    assert dashboard.count("state: 空调") == 1
    assert dashboard.count("state: 普通遥控器") == 2
    assert "action: repeat" not in dashboard
    assert "double_tap_action:" not in dashboard
    assert dashboard.count("perform_action: select.select_option") == 20
    assert dashboard.count("show_state: true") == 21
    for index in range(1, 21):
        assert f"sensor.{object_prefix}_slot_{index}_protocol" in dashboard
        assert f"button.{object_prefix}_learn_slot_{index}" in dashboard
        assert f"option: 槽位{index}" in dashboard
    for command in commands:
        assert f"{base_topic}/device/command/{command}/send" in dashboard
        assert f"{base_topic}/device/command/{command}/learn" in dashboard
    for index in (1, 2, 3, 4, 5, 6, 9, 10, *range(13, 31)):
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
    ac_update_body = bridge_source.split("void HomeAssistantBridge::publish_ac_update", 1)[1].split(
        "void HomeAssistantBridge::publish_profile", 1
    )[0]
    assert "publish_state(transport, ir)" in ac_update_body
    assert "publish_string(" not in ac_update_body
    profile_body = bridge_source.split("void HomeAssistantBridge::publish_profile", 1)[1].split(
        "void HomeAssistantBridge::publish_slot_state", 1
    )[0]
    assert "pending_profile_publish_ = true" in profile_body
    assert "publish_string(" not in profile_body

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
    controller_begin = controller_source.split("void RemoteController::begin()", 1)[1].split(
        "bool RemoteController::ensure_storage_layout", 1
    )[0]
    assert controller_begin.index("load_controller_state(&restored_slot)") < controller_begin.index(
        "active_slot_ = restored_slot"
    )
    assert controller_begin.index("active_slot_ = restored_slot") < controller_begin.index(
        "load_profile_from_slot(active_slot_, false)"
    )
    assert "persisted_active_slot_ = restored_slot" in controller_begin
    assert "schedule_controller_state_save();" in select_slot
    assert select_slot.index("schedule_controller_state_save();") < select_slot.index(
        "load_profile_from_slot(active_slot_, true)"
    )
    assert "ha_slot_state_dirty_ = true" in select_slot
    assert "ha_generic_state_dirty_ = true" in select_slot

    controller_state = controller_source.split("bool RemoteController::load_controller_state", 1)[1]
    assert '"controller_state"' in controller_state
    assert "APP_CONTROLLER_STATE_SLOT_A" in controller_state
    assert "APP_CONTROLLER_STATE_SLOT_B" in controller_state

    send_current = aircon_source.split("bool AirconIrService::send_current_state", 1)[1].split(
        "void AirconIrService::set_error", 1
    )[0]
    assert "attempt < 2U" in send_current
    assert "irremote_ra4m2_gpt_carrier_send_begin()" in send_current
    assert "irremote_ra4m2_gpt_carrier_send_end()" in send_current

    print(
        "HA realtime sync verified: sliced Discovery, delta slot/device state, all AC controls, "
        "single IR send, dynamic entities and retry passed"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
