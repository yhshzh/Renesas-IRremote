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
    success = next(line for line in lines if line.startswith("SUCCESS\t")).split("\t")
    assert success[1:] == ["1", "1", "1", "188", "72", "9"], success
    assert "RETRY_FIRST\t0" in lines
    assert "RETRY_SECOND\t1" in lines
    assert "PREEMPT\t0\t1\tra4m2_ir/84ffc3c2/learn/state" in lines
    assert "GENERIC_FAST\t1\tra4m2_ir/84ffc3c2/device/last_action/state\t主页" in lines
    assert "DISCOVERY_STABLE\t0" in lines
    assert "DISCOVERY_CHANGED\t60" in lines
    assert "SLOT_FAST\t1\tra4m2_ir/84ffc3c2/profile/active_slot/state\t槽位10" in lines
    assert "GENERIC_RETRY_FIRST\t0" in lines
    assert "GENERIC_RETRY_SECOND\t1\tra4m2_ir/84ffc3c2/device/last_action/state" in lines
    temperature = next(line for line in lines if line.startswith("TEMP_COMMAND\t")).split("\t")
    assert temperature[1:5] == ["1", "1", "1", "1"], temperature
    assert json.loads(temperature[5])["degrees"] == 26
    mode = next(line for line in lines if line.startswith("MODE_COMMAND\t")).split("\t")
    assert mode[1:5] == ["1", "1", "2", "2"], mode
    assert json.loads(mode[5]) == {"kind": "ac_set", "power": True, "mode": "heat"}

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

    print(
        "HA discovery verified: dynamic device/button names, stale entity removal, "
        "dashboard references and retry passed"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
