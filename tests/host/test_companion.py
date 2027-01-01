"""test_companion.py — a biblioteca Python oficial do MeshCore (pacote
"meshcore", a mesma família de código da app) liga-se ao FieldDeck MeshCore
como se fosse o telemóvel, por TCP, ao simulador mc_phone_sim.

Uso:  python test_companion.py ./mc_phone_sim
(precisa do pacote meshcore: pip install meshcore)
"""
import asyncio
import hashlib
import os
import subprocess
import sys
import tempfile
import time

from meshcore import EventType, MeshCore

PORT = 5123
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


async def wait_contacts(mc, names, timeout=25):
    end = time.time() + timeout
    while time.time() < end:
        r = await mc.commands.get_contacts()
        if r.type == EventType.CONTACTS:
            got = {c["adv_name"] for c in r.payload.values()}
            if all(n in got for n in names):
                return r.payload
        await asyncio.sleep(1)
    return {}


async def next_msg(mc, timeout=20):
    """Espera pelo aviso MESSAGES_WAITING e vai buscar a mensagem (SYNC_NEXT)."""
    end = time.time() + timeout
    while time.time() < end:
        r = await mc.commands.get_msg()
        if r.type in (EventType.CONTACT_MSG_RECV, EventType.CHANNEL_MSG_RECV):
            return r
        await asyncio.sleep(0.5)
    return None


async def main(sim_path):
    trigger = os.path.join(tempfile.mkdtemp(), "carla")
    sim = subprocess.Popen([sim_path, str(PORT), trigger], stdout=subprocess.PIPE, text=True,
                           env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
    sim.stdout.readline()  # "pronto na porta …"
    try:
        mc = await MeshCore.create_tcp("127.0.0.1", PORT, default_timeout=8)
        check(mc is not None, "ligação e APP_START")
        si = mc.self_info
        check(si.get("name") == "T-Deck CT7", f"nome do nó ({si.get('name')})")
        check(abs(si.get("radio_freq", 0) - 869.618) < 0.001 and si.get("radio_sf") == 7, "rádio Portugal 868")
        check(abs(si.get("adv_lat", 0) - 38.7369) < 1e-4, "posição")
        check(si.get("adv_type") == 1, "papel: chat (companion)")

        # logo ao ligar o rádio manda: o que a app envie sozinha é recusado
        r = await mc.commands.set_name("Intruso")
        check(r.type == EventType.ERROR, "nome no arranque recusado")
        r = await mc.commands.set_tx_power(3)
        check(r.type == EventType.ERROR, "potência no arranque recusada")
        r = await mc.commands.set_channel(2, "Intruso", os.urandom(16))
        check(r.type == EventType.ERROR, "canal no arranque recusado")
        r = await mc.commands.send_appstart()
        check(r.payload.get("name") == "T-Deck CT7" and r.payload.get("tx_power") != 3, "o rádio ficou como estava")
        await asyncio.sleep(5)

        r = await mc.commands.send_device_query()
        check(r.type == EventType.DEVICE_INFO and r.payload.get("fw ver") == 14, "DEVICE_QUERY (versão 14)")
        check(r.payload.get("model") == "LILYGO T-Deck Plus", f"modelo ({r.payload.get('model')})")

        contacts = await wait_contacts(mc, ["Rui", "Carla", "Monsanto"])
        check(len(contacts) >= 3, f"contactos ouvidos por adverts ({len(contacts)})")
        by_name = {c["adv_name"]: c for c in contacts.values()}

        # DM para o Rui (atrás do repetidor): MSG_SENT, ACK e a resposta dele
        rui = by_name.get("Rui")
        ack_ev = asyncio.get_event_loop().create_future()
        mc.subscribe(EventType.ACK, lambda e: ack_ev.done() or ack_ev.set_result(e))
        r = await mc.commands.send_msg(rui, "ola do telemovel")
        check(r.type == EventType.MSG_SENT, "DM enviada (RESP_SENT)")
        try:
            a = await asyncio.wait_for(ack_ev, 20)
            check(a.payload.get("code") == r.payload["expected_ack"].hex(), "ACK com o código esperado")
        except asyncio.TimeoutError:
            check(False, "ACK da DM")
        m = await next_msg(mc)
        check(m is not None and m.type == EventType.CONTACT_MSG_RECV and m.payload["text"] == "eco: ola do telemovel",
              f"resposta do Rui ({m.payload['text'] if m else None})")
        check(m is not None and m.payload["pubkey_prefix"] == rui["public_key"][:12], "remetente da DM")

        # canal Public: a Carla escreve, a app recebe
        open(trigger, "w").close()
        m = await next_msg(mc)
        check(m is not None and m.type == EventType.CHANNEL_MSG_RECV and m.payload["channel_idx"] == 0
              and m.payload["text"] == "Carla: ola do canal 1", f"mensagem no canal Public ({m.payload if m else None})")
        r = await mc.commands.send_chan_msg(0, "ola a todos")
        check(r.type == EventType.OK, "mensagem para o canal")

        r = await mc.commands.get_channel(1)
        check(r.type == EventType.CHANNEL_INFO and r.payload["channel_name"] == "#teste"
              and r.payload["channel_secret"] == hashlib.sha256(b"#teste").digest()[:16], "canal #teste (chave derivada)")
        key = os.urandom(16)
        r = await mc.commands.set_channel(2, "Privado", key)
        check(r.type == EventType.OK, "SET_CHANNEL")
        r = await mc.commands.get_channel(2)
        check(r.type == EventType.CHANNEL_INFO and r.payload["channel_name"] == "Privado"
              and r.payload["channel_secret"] == key, "canal novo guardado")
        r = await mc.commands.get_channel(9)
        check(r.type == EventType.ERROR, "canal inexistente dá erro")

        # repetidor: login e estado
        mons = by_name.get("Monsanto")
        r = await mc.commands.send_login_sync(mons, "segredo", timeout=15)
        check(r is not None and r.type == EventType.LOGIN_SUCCESS, "login no repetidor")
        r = await mc.commands._send_login_raw(mons, "errada")
        r = await mc.dispatcher.wait_for_event(EventType.LOGIN_FAILED, timeout=15)
        check(r is not None and r.type == EventType.LOGIN_FAILED, "palavra-passe errada recusada")
        r = await mc.commands.send_login_sync(mons, "segredo", timeout=15)
        st = await mc.commands.req_status_sync(mons, timeout=15)
        check(st is not None and st.get("bat") == 4080, f"estado do repetidor ({st and st.get('bat')} mV)")

        # definições do nó
        r = await mc.commands.set_name("CT7BRA movel")
        check(r.type == EventType.OK, "SET_ADVERT_NAME")
        r = await mc.commands.send_appstart()  # reler não volta a fechar a porta
        check(r.payload.get("name") == "CT7BRA movel", "nome novo no SELF_INFO")
        r = await mc.commands.set_tx_power(10)
        check(r.type == EventType.OK, "potência TX")
        r = await mc.commands.set_tx_power(30)
        check(r.type == EventType.ERROR, "potência acima do SX1262 recusada")
        r = await mc.commands.get_bat()
        check(r.type == EventType.BATTERY and r.payload.get("level") == 3987, "bateria")
        r = await mc.commands.get_time()
        check(r.type == EventType.CURRENT_TIME and r.payload["time"] > 1797757200, "hora do nó")
        r = await mc.commands.set_time(1797757200 + 86400 * 30)
        check(r.type == EventType.OK, "acertar a hora")
        r = await mc.commands.get_time()
        check(r.payload["time"] >= 1797757200 + 86400 * 30, "hora nova")
        r = await mc.commands.get_stats_packets()
        check(r.type == EventType.STATS_PACKETS and r.payload.get("recv", 0) > 0, "estatísticas de pacotes")
        r = await mc.commands.export_contact()
        check(r.type == EventType.CONTACT_URI and r.payload["uri"].startswith("meshcore://"), "exportar o próprio contacto")
        r = await mc.commands.export_private_key()
        check(r.type == EventType.DISABLED, "chave privada não sai do T-Deck")
        r = await mc.commands.send_advert(flood=False)
        check(r.type == EventType.OK, "advert")

        await mc.disconnect()
    finally:
        sim.terminate()
        out, _ = sim.communicate(timeout=10)
    # o que o ecrã do T-Deck guardou das mensagens da app
    print(out.strip().split("\n")[-1])
    check("mine=1 app=1 status=3 text=ola do telemovel" in out, "DM da app no histórico do T-Deck, entregue")
    check("mine=1 app=0 status=" in out and "text=ola a todos" in out, "mensagem de canal da app no histórico")
    check("text=eco: ola do telemovel" in out, "resposta também no ecrã do T-Deck")
    print(f"\ncompanion: {passes} passaram, {fails} falharam")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main(sys.argv[1] if len(sys.argv) > 1 else "./mc_phone_sim")))
