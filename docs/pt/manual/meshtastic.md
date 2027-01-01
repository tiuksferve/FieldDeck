# FieldDeck M-Powered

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
4. Junte os canais da sua rede (ver *Juntar canais sem escrever chaves*, abaixo).
5. Leve o T-Deck para o exterior até o GPS ganhar posição: o ícone fica verde.

Ao fim de 30 segundos o T-Deck anuncia-se à rede. Os vizinhos começam a
aparecer em **Nós**.

## Separadores

| | O que mostra |
|---|---|
| **Nós** | todos os nós ouvidos, em cartões de dois por linha: nome, sinal (SNR), saltos, bateria e há quanto tempo foram ouvidos (a distância e o modelo estão no detalhe) |
| **Mensagens** | os canais (0 a 7) e as conversas diretas |
| **Mapa** | os nós no mapa (online pelo Wi-Fi e guardado no cartão, ou num radar), com a rota do último traceroute e as ligações entre vizinhos |
| **Navegação** | bússola, distância e rumo até um nó escolhido, e o estado do GPS |
| **Traceroute** | o caminho até um nó, ida e volta, com o sinal em cada salto. `M` mostra-o no mapa |
| **Métricas** | oito páginas: ocupação do canal, tempo de emissão (limite de 10 %), qualidade do sinal, tráfego, fiabilidade, alcance e bateria |
| **Automações** | um "bot" que responde a comandos enviados por outros nós |
| **Sniffer** | todos os pacotes ouvidos, mesmo os que não consegue decifrar |
| **Espectro** | a banda dos 868 MHz, com o ruído e a ocupação do canal da rede (abaixo) |
| **Configuração** | utilizador, LoRa (com MQTT), canais, posição, som, Bluetooth, segurança (PKI), sistema, ações |

## Espectro

O separador **Espectro** mostra a banda dos 868 MHz: quem está a emitir, onde
está o ruído e como está o canal da rede. O rádio mede o nível de sinal numa
frequência de cada vez e percorre a faixa.

- **gráfico:** o último varrimento (barras), os máximos (amarelo) e o ruído de
  fundo (cinzento). A linha MP marca a frequência da rede e o traço por baixo a
  largura do canal. As sub-bandas da UE com limite de 1 % e 10 % ficam
  sombreadas;
- **cascata:** uma linha por varrimento, a mais recente em cima, com a cor pelo
  sinal acima do ruído;
- **indicadores do canal** (por baixo da cascata):

| Indicador | O que diz |
|---|---|
| ruído | o ruído de fundo no canal da rede. Verde abaixo de −105 dBm; laranja ou vermelho quer dizer interferência perto (um carregador, um ecrã, outro rádio) |
| descodifica até | o sinal mais fraco que ainda se lê com este ruído e o SF da rede (o SNR mínimo do LoRa). Com mais ruído, o alcance encolhe |
| ocupação | em quantos varrimentos recentes o canal tinha alguém a emitir (6 dB acima do fundo) |
| máx. fora do canal | o sinal mais forte no resto da faixa desde o último `X`: um vizinho barulhento ou outra rede |
| sub-banda | o limite de emissão da sub-banda onde a rede está (10 % por hora em 869,4–869,65 MHz) |

| Tecla | |
|---|---|
| OK | começa ou pára o varrimento |
| ↑ / ↓ | ↑ pormenor: 2 MHz centrados na frequência da rede (passos de 25 kHz); ↓ banda toda: 863–870 MHz (passos de 100 kHz) |
| ← → ou toque no gráfico | a varrer, move o cursor de frequência; parado, muda de separador |
| `C` | cursor no canal da rede |
| `F` | modo fixo: mede só a frequência do cursor e mostra os últimos 12 s e a ocupação |
| `S` | som no modo fixo: tiques mais rápidos quanto mais forte o sinal (para procurar uma fonte ou apontar uma antena) |
| `X` | limpa os máximos e a ocupação |

Enquanto o espectro varre, o T-Deck **não recebe nem emite**: as mensagens
que escrever, e as da app do telemóvel, esperam na fila. Ao sair do separador,
travar o T-Deck ou o ecrã apagar, o rádio volta à rede sozinho (na barra de cima
aparece `ESP` enquanto varre).

## Juntar canais sem escrever chaves

As chaves (PSK) são longas e não se escrevem à mão. Há três caminhos:

1. **Pela app Meshtastic no telemóvel** (o mais fácil): ligue o T-Deck à app
   (ver *App no telemóvel*, abaixo). Na app, em *Canais*, leia o código QR de
   outro nó ou abra o link do canal. A app manda os canais para o T-Deck.
2. **Pelo cartão SD**: crie o ficheiro `/fielddeck/meshtastic/channels.txt`
   com uma entrada por linha e use **Configuração › Importar canais do SD**:

   ```text
   # o URL completo de outro nó substitui os canais todos
   https://meshtastic.org/e/#CgcSAQE6AggN...
   # um URL com ?add=true junta os canais sem apagar os que já tem
   https://meshtastic.org/e/?add=true#CgUS...
   # ou um canal por linha: Nome;PSK;MQTT (o MQTT é opcional)
   Clube;Base64DaChaveCom16ou32Bytes=;off
   Emergencia;default;updown
   Aberto;none
   ```

   O terceiro campo diz o que o canal faz com o MQTT: `updown` (enviar e
   receber), `up` (só enviar), `down` (só receber) ou `off` (só rádio).
   Sem ele, o canal fica sem MQTT. Também se muda em **Definições → Canais →
   MQTT** ou pela app.

   O T-Deck não tem ligação MQTT própria. Estas opções guardam-se e vão para a
   app, mas só fazem efeito num nó que esteja ligado ao MQTT (um gateway).

   Um canal que já exista com o mesmo nome fica com a chave nova; os outros
   ocupam os lugares livres (até 8). Depois de importar, pode apagar o ficheiro.
3. **Pela consola série** (USB): `url https://meshtastic.org/e/#…`.

## Mensagens diretas cifradas (PKI)

Desde a versão 2.5, o Meshtastic cifra as mensagens diretas de ponta a ponta.
Cada nó tem um par de chaves, e a chave pública vai junto com o nome
(NodeInfo). O FieldDeck faz o mesmo:

- No primeiro arranque cria o par de chaves e guarda-o na memória do T-Deck.
  Trocar de app no Launcher ou repor os valores por defeito não muda as chaves.
- Uma direta só sai **cifrada com a chave do destino**. Se ainda não a conhecer,
  a mensagem fica marcada *falhou: sem a chave do destino* e o T-Deck pede-lhe
  a NodeInfo. Tente outra vez daí a pouco. Os nós Meshtastic oficiais fazem o mesmo.
- No cabeçalho da conversa aparece **cifrada (PKI)** com um cadeado. No
  pormenor do nó (*Nós* › clique) aparece `PKI`, `sem chave` ou, a vermelho,
  `chave mudou!`.
- **Chave mudou!** quer dizer que o nó anunciou uma chave diferente da que o
  T-Deck guardou. Pode ser um nó reinstalado ou alguém a fazer-se passar por
  ele. O T-Deck continua com a chave antiga. Se souber que o nó foi
  reinstalado, use **Repor chave** (`k` duas vezes) e o T-Deck aprende a nova.
- Em **Configuração › Segurança** vê o estado e a sua chave pública. Também
  pode **exportar** as chaves para `keys.txt` no cartão, como cópia de
  segurança. Guarde esse ficheiro noutro sítio e apague-o do cartão, porque a
  chave privada é a identidade do nó. Pode também **importar** uma chave
  privada (por exemplo, a que a app Meshtastic mostrava quando o T-Deck tinha
  o firmware oficial) ou **gerar chaves novas**.
- Com **Radioamador (DMs sem cifra)** ligado não há cifra, porque a lei não a
  permite a radioamadores. As diretas vão pela chave do canal.

> **Se o T-Deck já teve o firmware Meshtastic oficial**, os outros nós podem
> ainda guardar a chave antiga deste nó (o número do nó é o mesmo). Nesses
> nós, apague o T-Deck da lista de nós (ou importe no T-Deck a chave privada
> antiga). Depois disso aprendem a chave nova.

## Como fazer

**Enviar uma mensagem num canal:** em *Mensagens*, escolha o canal, escreva e
carregue em Enter. Debaixo da mensagem aparece se foi confirmada (outro nó a
retransmitiu) ou "enviada, não confirmada".

**Responder a uma mensagem:** na conversa, use ↑ para escolher a mensagem e
clique; o que escrever a seguir vai como resposta a ela.

**Mensagem direta:** em *Nós*, escolha o nó e carregue em `d`.

**Apagar conversas:** na lista de *Mensagens*, escolha a conversa e carregue
em `d` duas vezes. Numa direta, a conversa desaparece. Num canal, só se limpa o
histórico e o canal fica. Para apagar todas as diretas de uma vez, use
**Configuração › Ações › Apagar todas as diretas**, carregando duas vezes em OK.

**Acções sobre um nó** (em *Nós*, com o nó escolhido):

| Tecla | |
|---|---|
| `b` | procurar um nó pelo nome ou pelo ID (Enter fecha a pesquisa; Backspace na lista tira o filtro) |
| `s` | mudar a ordenação: recentes, sinal, distância, nome, **só RF** (ouvidos por rádio) e **só MQTT** |
| `f` | marcar como favorito ★ |
| `d` | mensagem direta |
| `t` | traceroute |
| `n` | navegar até ele |
| `m` | mostrá-lo no mapa |
| `p` / `i` | pedir a posição / pedir as informações do nó |
| `k` (duas vezes) | repor a chave PKI guardada desse nó |

**Ver a rota de um traceroute no mapa:** escolha o nó, carregue em `t` e
espere a resposta no separador *Traceroute*. Depois carregue em `M`. O mapa
mostra a ida (verde vivo, grossa) e a volta (verde escuro, fina), lado a lado,
com o SNR de cada salto. Um repetidor sem posição conhecida salta-se, e a
linha até ao seguinte fica tracejada. É como no MeshDeckWeb.

**Mapa online:** em *Configuração › Mapa*, ligue *Mapa online (Wi-Fi)* e
escreva a rede Wi-Fi. O que vir no mapa fica guardado no cartão para usar sem
rede, e serve também nas outras apps. O *Estilo do mapa* (escuro ou claro) não
depende do tema da app. Veja *Mapas* no manual geral.

**Ir ter com alguém:** escolha o nó e carregue em `n`. A *Navegação* mostra a
distância e uma seta. Em movimento, o cimo da bússola é a direção em que
caminha. Se preferir o norte sempre em cima, escolha *Configuração › Sistema ›
Bússola na navegação › norte em cima*. O seu rumo aparece então como um
triângulo amarelo na borda.

**Automações:** com o bot ligado, outros nós podem enviar-lhe `ping`, `info`,
`sinal`, `nos`, `dist`, `pos`, `hora` ou `ajuda`, e o T-Deck responde sozinho.
Espaço liga e desliga cada comando, `w` escolhe entre responder a todos ou só
aos favoritos, e o clique edita a resposta (com pré-visualização). Para criar
uma resposta sua, escreva `palavra: resposta` (o `:` está em Alt + H; `palavra=resposta` também serve). Há limites de frequência para não
encher o canal.

Nas respostas, as variáveis escrevem-se com `$` (uma tecla do T-Deck, ao lado
do `M`): por exemplo `ola: Olá $short, ouvi-te a $signal ($hops)`. Com a
resposta vazia, a pré-visualização mostra a lista: `$short`, `$name`, `$hops`,
`$signal`, `$snr`, `$rssi`, `$via`, `$dist`, `$bearing`, `$pos`, `$alt`,
`$date`, `$time`, `$battery`, entre outras. A forma `{short}` da app do
telemóvel e do MeshDeckWeb continua a funcionar.

**Som:** cada canal e as mensagens diretas podem ter aviso sonoro (duas notas
num canal, três a subir numa direta). Em *Mensagens*, `M` ou um toque longo
liga e desliga o som dessa conversa.

**App no telemóvel:** em **Configuração › App no telemóvel (Bluetooth) ›
Bluetooth**, ligue o Bluetooth. Na app Meshtastic procure `FieldDeck_xxxx` e
emparelhe com o PIN de 6 dígitos que aparece no T-Deck. O que escrever num lado
aparece no outro.

Cada app tem o seu PIN: o do M-Powered não serve no MeshCore. O PIN fica no ecrã
enquanto emparelha, e um PIN errado é assinalado. Se falhar várias vezes, o T-Deck
espera mais entre tentativas: elimine-o na lista Bluetooth do telemóvel e volte a
emparelhar.

Ao ligar, mandam as definições do T-Deck: o que a app envia sozinha nos primeiros
segundos é recusado. Depois disso, o que mudar na app é aceite, e o que mudar no
T-Deck aparece na app. Isto inclui dois módulos, que também estão em
**Configuração**:

- **Informação de vizinhos**: envia a lista dos nós que ouve diretamente, de 4 em
  4 horas ou mais. A lista vai sempre para a app do telemóvel. *também pelo rádio*
  envia-a também por LoRa, exceto no canal público de origem, como no firmware
  oficial.
- **MQTT**: servidor, utilizador, palavra-passe, tópico raiz e opções. O T-Deck
  guarda-as, mostra-as e devolve-as à app, mas **não se liga ao servidor MQTT**,
  nem sozinho nem através do telemóvel.

**Memória de definições:** todas as apps partilham uma pequena memória interna para
as definições e os emparelhamentos. **Configuração › Sistema** mostra quanto está
livre. Se usou o projeto quando se chamava MeshDeck, **Limpar restos do MeshDeck**
apaga essas definições e chaves antigas.

## O que fica guardado

Na pasta `/fielddeck/meshtastic/` do cartão:

- `nodes.bin` e `messages.bin`: os nós e as mensagens. Repõem-se ao ligar, e as
  idades continuam certas ("há 2 h" passa a "há 3 h" depois de uma hora
  desligado);
- `packets.csv`: o registo do Sniffer;
- `bluetooth.csv`: as ligações da app do telemóvel, útil quando a app não liga;
- `channels.txt`: os canais a importar (URLs ou linhas `Nome;PSK`);
- `keys.txt`: só existe se exportar as chaves (apague-o depois de o guardar).

Desligar no interruptor perde, no máximo, os últimos segundos de mensagens e
os últimos 5 minutos de nós. Sem cartão, nada fica guardado depois de desligar.

## Problemas

| No arranque | O que fazer |
|---|---|
| `Teclado não responde` | desligue e volte a ligar; o teclado demora a arrancar |
| `Sem cartão SD` | confirme que o cartão está em FAT32 e até 32 GB |
| `LoRa ERRO …` | o rádio não respondeu; confirme a antena e reinicie |

| Nas mensagens | O que fazer |
|---|---|
| *falhou: sem a chave do destino* | o T-Deck pediu a NodeInfo; espere um pouco e envie outra vez |
| *falhou: não tem a nossa chave* | o outro nó não conhece a chave do T-Deck; o T-Deck mandou-lhe a NodeInfo, tente outra vez |
| no outro nó aparece um erro de PKI | esse nó guardou uma chave antiga do T-Deck: apague o T-Deck da lista de nós dele |
| *chave mudou!* | ver *Mensagens diretas cifradas*, acima |
| nenhum nó aparece | confirme a região, o preset e os canais; saia para o exterior |
