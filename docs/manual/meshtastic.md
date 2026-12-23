# FieldDeck Meshtastic

[← Manual](README.md)

## O que é

Um nó [Meshtastic](https://meshtastic.org) completo no T-Deck. Usa o rádio LoRa
e o GPS do próprio aparelho e fala com qualquer outro nó Meshtastic: canais com
chave, mensagens diretas com confirmação, posição, telemetria e traceroute.

## Para que serve

Para conversar e acompanhar a rede **sem telemóvel**, no campo, numa
caminhada ou numa emergência. Mostra quem está por perto, a que distância e
com que sinal, e ajuda a perceber como a rede se comporta. Se quiser, a app
Meshtastic do telemóvel pode ligar-se ao T-Deck por Bluetooth ao mesmo tempo.

## Primeiros passos

1. Ligue a antena e o T-Deck. Espere pela animação de arranque.
2. Em **Configuração › Utilizador**, escreva o nome longo e o nome curto do nó.
3. Em **Configuração › LoRa**, confirme a região (em Portugal, EU_868) e o
   preset, que devem ser os da sua rede (normalmente LongFast).
4. Para usar os mesmos canais de outro nó, escolha uma das opções:
   - copie o URL de canais (o `https://meshtastic.org/e/#…`) para o ficheiro
     `/fielddeck/meshtastic/channels.txt` no cartão e use
     **Configuração › Importar URL do SD**;
   - ou cole-o pela consola série com o comando `url`.
5. Leve o T-Deck para o exterior até o GPS ganhar posição: o ícone fica verde.

Ao fim de 30 segundos o T-Deck anuncia-se à rede. Os vizinhos começam a
aparecer em **Nós**.

## Separadores

| | O que mostra |
|---|---|
| **Nós** | todos os nós ouvidos: nome, sinal (SNR), saltos, distância, bateria e há quanto tempo foram ouvidos |
| **Mensagens** | os canais (0 a 7) e as conversas diretas |
| **Mapa** | os nós no mapa (ou num radar), com as rotas do traceroute e as ligações entre vizinhos |
| **Navegação** | bússola, distância e rumo até um nó escolhido, e o estado do GPS |
| **Traceroute** | o caminho até um nó, ida e volta, com o sinal em cada salto |
| **Métricas** | oito páginas: ocupação do canal, tempo de emissão (limite de 10 %), qualidade do sinal, tráfego, fiabilidade, alcance e bateria |
| **Automações** | um "bot" que responde a comandos enviados por outros nós |
| **Sniffer** | todos os pacotes ouvidos, mesmo os que não consegue decifrar |
| **Configuração** | utilizador, LoRa, canais, posição, som, Bluetooth, sistema |

## Como fazer

**Enviar uma mensagem num canal:** em *Mensagens*, escolha o canal, escreva e
carregue em Enter. Debaixo da mensagem aparece se foi confirmada (outro nó a
retransmitiu) ou "enviada, não confirmada".

**Responder a uma mensagem:** na conversa, use ↑ para escolher a mensagem e
clique; o que escrever a seguir vai como resposta a ela.

**Mensagem direta:** em *Nós*, escolha o nó e carregue em `d`.

**Acções sobre um nó** (em *Nós*, com o nó escolhido):

| Tecla | |
|---|---|
| `s` | mudar a ordenação (recentes, sinal, distância, nome) |
| `f` | marcar como favorito ★ |
| `d` | mensagem direta |
| `t` | traceroute |
| `n` | navegar até ele |
| `m` | mostrá-lo no mapa |
| `p` / `i` | pedir a posição / pedir as informações do nó |

**Ir ter com alguém:** escolha o nó e carregue em `n`. A *Navegação* mostra a
distância e uma seta. Em movimento, o cimo da bússola é a direção em que
caminha.

**Automações:** com o bot ligado, outros nós podem enviar-lhe `ping`, `info`,
`sinal`, `nos`, `dist`, `pos`, `hora` ou `ajuda`, e o T-Deck responde sozinho.
Espaço liga e desliga cada comando, `w` escolhe entre responder a todos ou só
aos favoritos, e o clique edita a resposta (com pré-visualização). Para criar
uma resposta sua, escreva `palavra=resposta`. Há limites de frequência para não
encher o canal.

**Som:** cada canal e as mensagens diretas podem ter aviso sonoro (duas notas
num canal, três a subir numa direta). Em *Mensagens*, `M` ou um toque longo
liga e desliga o som dessa conversa.

**App no telemóvel:** em **Configuração › App Meshtastic no telemóvel ›
Bluetooth**, ligue o Bluetooth. Na app Meshtastic procure `FieldDeck_xxxx` e
emparelhe com o PIN de 6 dígitos que aparece no T-Deck. O que escrever num lado
aparece no outro.

## O que fica guardado

Na pasta `/fielddeck/meshtastic/` do cartão:

- `nodes.bin` e `messages.bin`: os nós e as mensagens. Repõem-se ao ligar, e as
  idades continuam certas ("há 2 h" passa a "há 3 h" depois de uma hora
  desligado);
- `packets.csv`: o registo do Sniffer;
- `channels.txt`: o URL de canais a importar.

Desligar no interruptor perde, no máximo, os últimos segundos de mensagens e
os últimos 5 minutos de nós. Sem cartão, nada fica guardado depois de desligar.

## Problemas

| No arranque | O que fazer |
|---|---|
| `Teclado não responde` | desligue e volte a ligar; o teclado demora a arrancar |
| `Sem cartão SD` | confirme que o cartão está em FAT32 e até 32 GB |
| `LoRa ERRO …` | o rádio não respondeu; confirme a antena e reinicie |
| nenhum nó aparece | confirme a região, o preset e os canais; saia para o exterior |
