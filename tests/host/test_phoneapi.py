"""test_phoneapi.py — a biblioteca Python oficial do Meshtastic liga-se ao
FieldDeck Meshtastic como se fosse o telemóvel (TCPInterface, o mesmo protocolo
ToRadio/FromRadio que a app usa por BLE), ao simulador phone_sim.

Uso:  python test_phoneapi.py ./phone_sim
"""
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

from pubsub import pub
from meshtastic.tcp_interface import TCPInterface
from meshtastic.protobuf import channel_pb2

PORT = 4433
A, B, C = 0xA1A1A1A1, 0xB2B2B2B2, 0xC3C3C3C3
fails = 0
passes = 0


def check(cond, what):
    global fails, passes
    if cond:
        passes += 1
        print("  ok  ", what)
    else:
        fails += 1
        print("FALHOU", what)


def wait(pred, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.2)
    return False


def main(sim_path):
    trigger = os.path.join(tempfile.mkdtemp(), "c")
    sim = subprocess.Popen([sim_path, str(PORT), trigger], stdout=subprocess.PIPE, text=True,
                           env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
    sim.stdout.readline()
    texts = []

    def on_text(packet, interface):  # o pubsub guarda só referências fracas: função com nome
        texts.append(packet)

    pub.subscribe(on_text, "meshtastic.receive.text")
    time.sleep(4)  # NodeInfo dos três a circular
    try:
        iface = TCPInterface("127.0.0.1", portNumber=PORT, timeout=15)
        check(iface.myInfo is not None and iface.myInfo.my_node_num == A, "MyNodeInfo (número do nó)")
        check(iface.metadata is not None and iface.metadata.hw_model == 50, "DeviceMetadata (T_DECK)")
        lora = iface.localNode.localConfig.lora
        check(lora.region == 3 and lora.use_preset, f"LoRa: região EU_868 ({lora.region})")
        check(iface.localNode.localConfig.bluetooth.fixed_pin == 482915, "PIN do Bluetooth")
        chans = iface.localNode.channels
        check(len(chans) == 8 and chans[0].role == channel_pb2.Channel.Role.PRIMARY, "8 canais, primário")
        check(chans[1].role == channel_pb2.Channel.Role.SECONDARY and chans[1].settings.name == "Teste"
              and len(chans[1].settings.psk) == 16, "canal secundário com PSK")
        check(chans[2].role == channel_pb2.Channel.Role.DISABLED, "canal 2 desligado")
        # logo ao ligar o rádio manda: o que a app envie sozinha é recusado
        admin, naks = [], []

        def on_admin(packet, interface):
            admin.append(packet["decoded"]["admin"]["raw"])

        def on_routing(packet, interface):
            naks.append(packet["decoded"]["routing"].get("errorReason"))

        pub.subscribe(on_admin, "meshtastic.receive.admin")
        pub.subscribe(on_routing, "meshtastic.receive.routing")
        iface.localNode.setOwner("Intruso", "INTR")
        time.sleep(0.5)
        iface.localNode.localConfig.lora.hop_limit = 7
        iface.localNode.writeConfig("lora")
        time.sleep(0.5)
        bad = iface.localNode.channels[2]
        bad.role = channel_pb2.Channel.Role.SECONDARY
        bad.settings.name = "Intruso"
        iface.localNode.writeChannel(2)
        check(wait(lambda: naks.count("NOT_AUTHORIZED") >= 3, 8), f"alterações da app recusadas ({naks})")

        def pushed(field, pred):
            return any(a.HasField(field) and pred(getattr(a, field)) for a in admin)

        check(wait(lambda: pushed("get_config_response", lambda c: c.HasField("lora") and c.lora.hop_limit == 3), 8),
              "a app volta a receber o hop_limit do rádio")
        check(wait(lambda: pushed("get_channel_response", lambda c: c.index == 2 and c.role == 0), 8),
              "e o canal 2 desligado")

        open(trigger + "-w", "w").close()
        time.sleep(0.3)

        # passado o arranque a app administra; pedir a configuração outra vez não o repete
        time.sleep(5)
        iface.localNode.setOwner("Mudado na app", "APP")
        check(wait(lambda: iface.nodesByNum[A]["user"]["longName"] == "Mudado na app", 8),
              "mudança feita depois pela pessoa na app é aceite")
        iface._startConfig()
        iface.localNode.setOwner("Outra vez", "APP2")
        check(wait(lambda: iface.nodesByNum[A]["user"]["longName"] == "Outra vez", 8),
              "e continua aceite se a app reler a configuração")
        check(naks.count("NOT_AUTHORIZED") == 3, f"sem mais recusas ({naks})")

        ok = wait(lambda: iface.nodesByNum and B in iface.nodesByNum and C in iface.nodesByNum, 15)
        check(ok, f"nós B e C na lista ({sorted(hex(n) for n in (iface.nodesByNum or {}))})")
        me = iface.nodesByNum.get(A, {})
        check(me.get("user", {}).get("hwModel") == "T_DECK", "o próprio nó com hw_model T_DECK")

        # DM para o C (atrás do B): ACK do destino e resposta
        acked = threading.Event()
        result = {}

        def on_ack(packet):
            result["p"] = packet
            acked.set()

        iface.sendData(b"ola do telemovel", destinationId=C, portNum=1, wantAck=True, onResponse=on_ack,
                       onResponseAckPermitted=True)
        check(acked.wait(25), "resposta de encaminhamento à DM")
        r = result.get("p", {})
        err = r.get("decoded", {}).get("routing", {}).get("errorReason", "NONE")
        check(err == "NONE" and r.get("from") == C, f"ACK vindo do destino ({err}, from {hex(r.get('from', 0))})")
        check(wait(lambda: any(p["decoded"].get("text") == "eco: ola do telemovel" for p in texts)),
              "eco do C chega à app")

        # canal: o C escreve, a app recebe
        open(trigger, "w").close()
        check(wait(lambda: any(p["decoded"].get("text") == "ola do canal 1" and p.get("to") == 0xFFFFFFFF
                               for p in texts)), "mensagem de canal chega à app")
        bc = threading.Event()
        iface.sendData(b"ola a todos", portNum=1, wantAck=True, onResponse=lambda p: bc.set(),
                       onResponseAckPermitted=True)
        check(bc.wait(25), "ACK implícito da mensagem de canal (alguém retransmitiu)")

        open(trigger + "-a", "w").close()
        check(wait(lambda: any(p["decoded"].get("text") == "escrito no T-Deck" and p.get("from") == A for p in texts)),
              "texto escrito no ecrã do T-Deck aparece na app")

        # heartbeat: o rádio responde com o estado da fila
        iface.queueStatus = None
        iface.sendHeartbeat()
        check(wait(lambda: iface.queueStatus is not None, 5), "o heartbeat tem resposta")

        # mudar no rádio muda na app, sem voltar a ligar
        admin.clear()
        open(trigger + "-r", "w").close()
        check(wait(lambda: pushed("get_config_response", lambda c: c.HasField("lora") and c.lora.hop_limit == 6), 8),
              "hop_limit mudado no rádio chega à app")
        check(wait(lambda: pushed("get_channel_response", lambda c: c.index == 1 and c.settings.name == "Radio1"), 8),
              "nome do canal mudado no rádio chega à app")
        check(wait(lambda: pushed("get_module_config_response",
                                  lambda c: c.telemetry.device_update_interval == 2700), 8), "e a telemetria")
        check(wait(lambda: pushed("get_module_config_response", lambda c: c.mqtt.json_enabled and
                                  c.mqtt.address == "mqtt.meshtastic.org"), 8), "e o MQTT")
        check(wait(lambda: pushed("get_module_config_response",
                                  lambda c: c.neighbor_info.update_interval == 28800), 8), "e os vizinhos")
        check(wait(lambda: iface.nodesByNum[A]["user"]["longName"] == "Mudado no radio", 8), "e o nome do nó")

        # a app administra o rádio
        iface.localNode.setOwner("CT7BRA movel", "CT7M")
        time.sleep(1)
        # A app abre a edição (begin_edit_settings) e pode não a fechar: tem de aplicar na mesma.
        iface.localNode.beginSettingsTransaction()
        time.sleep(1)
        lora = iface.localNode.localConfig.lora
        lora.hop_limit = 5
        lora.ignore_mqtt = True
        iface.localNode.writeConfig("lora")
        time.sleep(1)
        iface.localNode.moduleConfig.telemetry.device_update_interval = 3600
        iface.localNode.writeConfig("telemetry")
        time.sleep(1)
        mod = iface.localNode.moduleConfig
        mod.mqtt.enabled = True
        mod.mqtt.address = "a" * 63  # o maior que o protocolo permite tem de caber na resposta
        mod.mqtt.username = "u" * 63
        mod.mqtt.password = "p" * 31
        mod.mqtt.root = "msh/EU_868/PT"
        mod.mqtt.proxy_to_client_enabled = True
        admin.clear()
        iface.localNode.writeConfig("mqtt")
        check(wait(lambda: pushed("get_module_config_response", lambda c: c.mqtt.address == "a" * 63 and
                                  c.mqtt.password == "p" * 31 and c.mqtt.proxy_to_client_enabled), 8),
              "MQTT mudado na app volta confirmado pelo rádio")
        mod.neighbor_info.enabled = True
        mod.neighbor_info.update_interval = 600  # abaixo do mínimo
        mod.neighbor_info.transmit_over_lora = True
        iface.localNode.writeConfig("neighbor_info")
        check(wait(lambda: pushed("get_module_config_response", lambda c: c.neighbor_info.enabled and
                                  c.neighbor_info.update_interval == 21600), 8),
              "vizinhos mudados na app, com o intervalo mínimo do firmware")
        ch = iface.localNode.channels[2]
        ch.role = channel_pb2.Channel.Role.SECONDARY
        ch.settings.name = "Novo"
        ch.settings.psk = os.urandom(16)
        iface.localNode.writeChannel(2)
        time.sleep(1)
        iface.localNode.getMetadata()
        check(iface.metadata.firmware_version.endswith("fielddeck"), f"versão ({iface.metadata.firmware_version})")
        iface.localNode.requestConfig(iface.localNode.localConfig.DESCRIPTOR.fields_by_name["lora"])
        time.sleep(2)
        check(iface.localNode.localConfig.lora.hop_limit == 5, "get_config devolve o hop_limit novo")
        check(iface.localNode.localConfig.lora.ignore_mqtt, "get_config devolve o ignore_mqtt")
        iface._sendDisconnect()
        time.sleep(0.5)
        iface.close()
    finally:
        sim.terminate()
        out, _ = sim.communicate(timeout=10)
    last = out.strip().split("\n")[-1]
    print(last)
    check(re.search(r"recusas=3 hop=3 ch2= dono=(?!Intruso)", out), "nada do que a app pediu ficou no rádio")
    check("dono=CT7BRA movel/CT7M" in last, "set_owner guardado")
    check("hop=5" in last, "set_config lora aplicado mesmo sem commit_edit_settings")
    check("mqtt=ign" in last, "ignore_mqtt guardado")
    check("tel=60" in last, "intervalo da telemetria (módulo) guardado")
    check(f"servidor={'a' * 63}/msh/EU_868/PT/1" in last, "MQTT guardado")
    check("viz=1/21600/1" in last, "vizinhos guardados")
    check(re.search(r"adeus=[1-9]", last), "a despedida da app liberta a ligação")
    check("ch2=Novo" in last, "set_channel guardado")
    check(f"from={A:08x} to={C:08x} ch=0 status=4 text=ola do telemovel" in out, "DM da app no ecrã do T-Deck, entregue")
    check("text=eco: ola do telemovel" in out, "resposta também no ecrã do T-Deck")
    check("text=ola a todos" in out, "mensagem de canal da app no ecrã")
    print(f"\nphoneapi: {passes} passaram, {fails} falharam")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "./phone_sim"))
