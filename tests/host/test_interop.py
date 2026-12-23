"""Interoperabilidade: a camada C++ (meshtool) contra a referência Python.

Os protobufs vêm da biblioteca oficial `meshtastic`; a cifra é reproduzida com
`cryptography` (AES-CTR, nonce = packetId u64 LE · from u32 LE · 0u32), como o
CryptoEngine do firmware. Correr: make -C tests/host test
"""
import base64
import os
import random
import struct
import subprocess
import sys

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from meshtastic.protobuf import apponly_pb2, channel_pb2, config_pb2, mesh_pb2, portnums_pb2, telemetry_pb2

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "meshtool")
DEFAULT_KEY = bytes.fromhex("d4f1bb3a20290759f0bcffabcf4e6901")
FAILS = []


os.environ.setdefault("ASAN_OPTIONS", "detect_leaks=0")


def tool(*args):
    return subprocess.run([TOOL, *map(str, args)], check=True, capture_output=True, text=True).stdout.strip()


def check(name, cond, detail=""):
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else f"  {detail}"))
    if not cond:
        FAILS.append(name)


def expand(psk_b64):
    psk = base64.b64decode(psk_b64)
    if len(psk) == 1:
        return DEFAULT_KEY[:15] + bytes([(DEFAULT_KEY[15] + psk[0] - 1) & 0xFF]) if psk[0] else b""
    return psk


def ref_hash(name, key):
    h = 0
    for b in name.encode() + key:
        h ^= b
    return h


def ref_crypt(key, sender, pid, data):
    if not key:
        return data
    nonce = struct.pack("<QI", pid, sender) + b"\0\0\0\0"
    c = Cipher(algorithms.AES(key), modes.CTR(nonce)).encryptor()
    return c.update(data) + c.finalize()


def ref_packet(key, chname, sender, to, pid, data: mesh_pb2.Data, hop_limit=3, hop_start=3, want_ack=False):
    flags = (hop_limit & 7) | (0x08 if want_ack else 0) | ((hop_start & 7) << 5)
    hdr = struct.pack("<IIIBBBB", to, sender, pid, flags, ref_hash(chname, key), 0, sender & 0xFF)
    return hdr + ref_crypt(key, sender, pid, data.SerializeToString())


def main():
    # ── hash do canal e frequências ──
    check("hash LongFast/AQ== == 8", tool("hash", "LongFast", "AQ==") == "8")
    for name, psk in [("LongFast", "AQ=="), ("Portugal", "AQ=="), ("Privado", base64.b64encode(os.urandom(32)).decode()),
                      ("Teste", base64.b64encode(os.urandom(16)).decode()), ("Aberto", "AA==")]:
        check(f"hash {name}", tool("hash", name, psk) == str(ref_hash(name, expand(psk))))
    f, n = tool("freq", 3, 0, "LongFast").split()
    check("EU_868 LongFast 869.525 MHz", f == "869.5250" and n == "1", f"{f} {n}")
    f, n = tool("freq", 1, 0, "LongFast").split()
    check("US LongFast 906.875 MHz", f == "906.8750" and n == "104", f"{f} {n}")
    f, _ = tool("freq", 1, 0, "LongFast", 20).split()
    check("US slot 20 == automático", f == "906.8750", f)
    a = int(tool("airtime", 0, 50))
    check("airtime LongFast 50 B ~ 0,5-0,7 s", 450 < a < 750, a)

    # ── texto C++ → Python ──
    key = expand("AQ==")
    for i in range(20):
        sender, pid = random.getrandbits(32), random.getrandbits(32)
        text = random.choice(["Olá mesh! ção ã é", "ping", "x" * 200, "🏓 pong"])
        to = random.choice([0xFFFFFFFF, random.getrandbits(32)])
        pkt = bytes.fromhex(tool("text", "AQ==", "LongFast", sender, to, pid, text))
        to2, s2, p2, flags, h, _nh, relay = struct.unpack("<IIIBBBB", pkt[:16])
        d = mesh_pb2.Data()
        d.ParseFromString(ref_crypt(key, sender, pid, pkt[16:]))
        ok = (to2, s2, p2, h) == (to, sender, pid, 8) and d.portnum == portnums_pb2.TEXT_MESSAGE_APP \
            and d.payload.decode() == text and (flags & 7) == 3 and bool(flags & 8) == (to != 0xFFFFFFFF)
        check(f"texto C++→py #{i}", ok, f"{d} flags={flags:#x}")
        # e o pacote byte a byte igual ao de referência
        ref = mesh_pb2.Data(portnum=portnums_pb2.TEXT_MESSAGE_APP, payload=text.encode(), bitfield=1)
        refpkt = ref_packet(key, "LongFast", sender, to, pid, ref, want_ack=to != 0xFFFFFFFF)
        check(f"texto bytes iguais #{i}", refpkt == pkt, f"\n{refpkt.hex()}\n{pkt.hex()}")

    # ── Python → C++ (todos os tipos que decodificamos) ──
    sender, pid = 0xDEADBEEF, 0x01020304
    user = mesh_pb2.User(id="!deadbeef", long_name="Nó do Tiago ção", short_name="TIA", hw_model=50, role=1)
    pkt = ref_packet(key, "LongFast", sender, 0xFFFFFFFF, pid,
                     mesh_pb2.Data(portnum=portnums_pb2.NODEINFO_APP, payload=user.SerializeToString(), want_response=True))
    out = tool("decode", "AQ==", pkt.hex())
    check("nodeinfo py→C++", "user id=!deadbeef long=Nó do Tiago ção short=TIA hw=50 role=1" in out
          and "want_response=1" in out, out)

    pos = mesh_pb2.Position(latitude_i=387223456, longitude_i=-91393456, altitude=-12, time=1766200000, sats_in_view=9)
    pkt = ref_packet(key, "LongFast", sender, 0xFFFFFFFF, pid + 1,
                     mesh_pb2.Data(portnum=portnums_pb2.POSITION_APP, payload=pos.SerializeToString()))
    out = tool("decode", "AQ==", pkt.hex())
    check("position py→C++", "pos lat=387223456 lon=-91393456 alt=-12 time=1766200000 sats=9" in out, out)

    tel = telemetry_pb2.Telemetry(time=5, device_metrics=telemetry_pb2.DeviceMetrics(
        battery_level=101, voltage=4.2, channel_utilization=7.5, air_util_tx=0.5, uptime_seconds=99))
    pkt = ref_packet(key, "LongFast", sender, 0xFFFFFFFF, pid + 2,
                     mesh_pb2.Data(portnum=portnums_pb2.TELEMETRY_APP, payload=tel.SerializeToString()))
    out = tool("decode", "AQ==", pkt.hex())
    check("telemetry py→C++", "kind=1 bat=101 volt=4.200 chu=7.50 air=0.50 up=99" in out, out)

    env = telemetry_pb2.Telemetry(environment_metrics=telemetry_pb2.EnvironmentMetrics(temperature=21.5))
    pkt = ref_packet(key, "LongFast", sender, 0xFFFFFFFF, pid + 3,
                     mesh_pb2.Data(portnum=portnums_pb2.TELEMETRY_APP, payload=env.SerializeToString()))
    out = tool("decode", "AQ==", pkt.hex())
    check("environment py→C++", "kind=2" in out and "temp=21.50" in out, out)

    rd = mesh_pb2.RouteDiscovery(route=[0x11111111, 0x22222222], snr_towards=[24, -10, 5], route_back=[0x33333333])
    pkt = ref_packet(key, "LongFast", sender, 0x12345678, pid + 4,
                     mesh_pb2.Data(portnum=portnums_pb2.TRACEROUTE_APP, payload=rd.SerializeToString(), request_id=77))
    out = tool("decode", "AQ==", pkt.hex())
    check("traceroute py→C++", "route 11111111 22222222 snr 24 -10 5 back 33333333" in out and "request_id=77" in out, out)

    ack = mesh_pb2.Routing(error_reason=mesh_pb2.Routing.Error.NONE)
    data = mesh_pb2.Data(portnum=portnums_pb2.ROUTING_APP, payload=ack.SerializeToString(), request_id=0xABCDEF)
    pkt = ref_packet(key, "LongFast", sender, 0x12345678, pid + 5, data)
    out = tool("decode", "AQ==", pkt.hex())
    check("routing ack py→C++", "routing kind=2 err=0" in out and f"request_id={0xABCDEF}" in out, out)

    # chave errada não deve passar como pacote válido (na maioria das vezes)
    wrong = base64.b64encode(os.urandom(16)).decode()
    bad = sum(1 for i in range(50) if "ERR" not in subprocess.run(
        [TOOL, "decode", wrong, ref_packet(key, "LongFast", sender, 0xFFFFFFFF, i,
                                           mesh_pb2.Data(portnum=1, payload=b"ola mundo teste")).hex()],
        capture_output=True, text=True).stdout)
    check("chave errada rejeitada (>=45/50)", bad <= 5, bad)

    # ── C++ encode → Python parse ──
    u = mesh_pb2.User(); u.ParseFromString(bytes.fromhex(tool("encode", "user")))
    check("user C++→py", (u.id, u.long_name, u.short_name, u.hw_model, u.role) ==
          ("!a1b2c3d4", "FieldDeck Teste ção", "MDT", 50, 1), u)
    p = mesh_pb2.Position(); p.ParseFromString(bytes.fromhex(tool("encode", "position")))
    check("position C++→py", (p.latitude_i, p.longitude_i, p.altitude, p.time, p.sats_in_view, p.precision_bits) ==
          (387223456, -91393456, -12, 1766200000, 9, 32), p)
    t = telemetry_pb2.Telemetry(); t.ParseFromString(bytes.fromhex(tool("encode", "telemetry")))
    dm = t.device_metrics
    check("telemetry C++→py", t.time == 1766200000 and dm.battery_level == 87 and abs(dm.voltage - 4.05) < 1e-5
          and abs(dm.channel_utilization - 12.5) < 1e-5 and dm.uptime_seconds == 3600, t)
    r = mesh_pb2.RouteDiscovery(); r.ParseFromString(bytes.fromhex(tool("encode", "route")))
    check("route C++→py", list(r.route) == [0x11111111, 0x22222222] and list(r.snr_towards) == [24, -10, 5], r)
    a = mesh_pb2.Routing(); a.ParseFromString(bytes.fromhex(tool("encode", "ack")))
    check("ack C++→py", a.WhichOneof("variant") == "error_reason" and a.error_reason == 0, a)

    # ── URL de canais (ChannelSet), como a app e o MeshDeckWeb o geram ──
    cs = apponly_pb2.ChannelSet()
    names = ["", "Teste", "SOS", "Plano_3-3-3", "NarrowFast", "Iberia", "PT2EBR", "CT7BRA"]
    psks = [b"\x01", os.urandom(32), b"\x01", os.urandom(32), b"\x01", b"\x01", os.urandom(16), os.urandom(32)]
    precs = [19, 10, 10, 10, 10, 0, None, None]
    for name, psk, prec in zip(names, psks, precs):
        st = cs.settings.add(psk=psk, name=name)
        if prec is not None:
            st.module_settings.position_precision = prec
    cs.lora_config.CopyFrom(config_pb2.Config.LoRaConfig(
        use_preset=True, modem_preset=0, region=3, hop_limit=5, tx_enabled=True, channel_num=1))
    url = "https://meshtastic.org/e/#" + base64.urlsafe_b64encode(cs.SerializeToString()).decode().rstrip("=")
    out = tool("url", url).splitlines()
    check("url: cabeçalho", out[0] == "n=8 region=3 preset=0 hop=5 slot=1 power=22", out[0])
    for i, (name, psk, prec) in enumerate(zip(names, psks, precs)):
        exp_prec = prec if prec is not None else (32 if i == 0 else 0)
        exp_hash = ref_hash(name or "LongFast", expand(base64.b64encode(psk).decode()))
        line = out[1 + i]
        ok = (f"en=1 name={name} psk={base64.b64encode(psk).decode()} prec={exp_prec} hash={exp_hash}") in line
        check(f"url: canal {i} {name or 'LongFast'}", ok, line)
    # "Adicionar canal" (?add=true) e URL sem LoRa
    cs2 = apponly_pb2.ChannelSet()
    cs2.settings.add(psk=b"\x01", name="Extra")
    url2 = "https://meshtastic.org/e/?add=true#" + base64.urlsafe_b64encode(cs2.SerializeToString()).decode().rstrip("=")
    out = tool("url", url2).splitlines()
    check("url ?add=true sem LoRa", out[0].startswith("n=1 region=3 preset=0 hop=3") and "name=Extra" in out[1], out[:2])
    bad = subprocess.run([TOOL, "url", "https://meshtastic.org/e/#%%%"], capture_output=True, text=True).stdout
    check("url inválido rejeitado", bad.startswith("ERR"), bad)

    print(f"\n{'OK' if not FAILS else 'FALHOU'}: {len(FAILS)} falhas")
    sys.exit(1 if FAILS else 0)


if __name__ == "__main__":
    main()
