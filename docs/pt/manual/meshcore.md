# FieldDeck para MeshCore

[← Manual](README.md)

## O que é

Um cliente [MeshCore](https://github.com/meshcore-dev/MeshCore) completo no
T-Deck, como a app companion mas sem telemóvel. Usa a biblioteca oficial do
MeshCore, por isso fala com qualquer nó, repetidor ou room MeshCore.

## Para que serve

Para conversar numa rede MeshCore, onde as mensagens viajam por
**repetidores** fixos e não por todos os nós. A rede organiza-se de outra
forma, por isso a interface também:

- em vez de *nós*, há **contactos**: cada um tem uma chave e um tipo (pessoa,
  repetidor, room ou sensor) e aparece quando se ouve o anúncio dele (*advert*);
- as mensagens diretas seguem um **caminho** de repetidores, e o T-Deck mostra
  quando foram entregues;
- as **rooms** são salas de conversa guardadas num servidor da rede.

## Primeiros passos

1. Ligue a antena e o T-Deck. No primeiro arranque, a identidade do nó (a sua
   chave) é criada e guardada.
2. Em **Configuração**, escreva o nome do nó.
3. Escolha o preset de rádio da sua comunidade. Em Portugal:
   *Portugal 868* (869,618 MHz, SF7, 62,5 kHz, 4/6). Também há EU/UK Narrow e
   Wide, EUA, Austrália, Nova Zelândia, ou valores à mão.
   Logo abaixo, *Hash de rota* diz com quantos bytes cada repetidor se
   identifica no caminho das mensagens que envia: 2 bytes por defeito (até 32
   saltos e muito menos confusão entre repetidores), 1 byte para redes com
   repetidores antigos, 3 bytes para redes muito grandes. As mensagens que
   recebe chegam sempre, seja qual for o tamanho. A app MeshCore no telemóvel
   também o pode mudar.
   *Região (flood scope)*: se os repetidores da sua zona usam regiões, escreva
   o nome da região (por exemplo `pt`, sem ou com `#`), igual ao dos
   repetidores, maiúsculas incluídas. As mensagens que envia em inundação levam
   então o código dessa região. Vazio = sem região (o normal).
4. Em **Contactos**, carregue em `A` para enviar o seu advert: os outros passam
   a vê-lo.
5. Espere pelos adverts dos vizinhos. Os contactos aparecem sozinhos, se
   *Configuração › Adicionar ao ouvir advert* estiver ligado. Se estiver
   desligado, ficam em *descobertos* e adicionam-se em *Configuração ›
   Adicionar descobertos*.

## Separadores

| | O que mostra |
|---|---|
| **Contactos** | pessoas, repetidores, rooms e sensores ouvidos, em cartões de dois por linha: tipo, saltos, sinal (ouvidos diretamente) ou distância, e há quanto tempo foram ouvidos |
| **Mensagens** | canais, conversas diretas e rooms. Num canal, ↑↓ escolhe uma mensagem e `OK` responde (sai como `@[Nome] texto`, como na app MeshCore; as respostas mostram a mensagem citada). `Del` duas vezes apaga a conversa (num canal, só as mensagens) |
| **Canais** | os canais de grupo ouvidos no ar, mesmo os que ainda não tem, e a procura por `#nome` |
| **Mapa** | os contactos com posição (os descobertos, ainda por adicionar, a cinzento) e o caminho até ao contacto escolhido, repetidor a repetidor: verde vivo e grosso pela rota direta, verde escuro e fino pelo caminho do último advert, tracejado onde falta a posição de um repetidor. Online pelo Wi-Fi e guardado no cartão (*Configuração › Mapa*). Sem fix de GPS, a sua posição é a última conhecida |
| **Navegação** | bússola, distância e rumo até um contacto (o cimo segue o rumo do GPS ou fica no norte, à escolha em *Configuração › Sistema*) |
| **Repetidores** | entrar num repetidor, ver o estado dele e abrir as rooms |
| **Métricas** | visão geral, qualidade do sinal, tempo até à confirmação, repetidores do último salto, receção do rádio (erros de CRC e atrasos a ler pacotes) e o tempo no ar gasto na última hora |
| **Sniffer** | todos os pacotes ouvidos, com os tipos MeshCore |
| **Espectro** | a banda dos 868 MHz, com o ruído e a ocupação do canal da rede (abaixo) |
| **Configuração** | nome, chave pública, adverts, rádio, canais, posição, som, Bluetooth, mapa online (Wi-Fi e estilo, comuns às apps), sistema |

## Espectro

O separador **Espectro** mostra a banda dos 868 MHz: quem está a emitir, onde
está o ruído e como está o canal da rede. O rádio mede o nível de sinal numa
frequência de cada vez e percorre a faixa.

- **gráfico:** o último varrimento (barras), os máximos (amarelo) e o ruído de
  fundo (cinzento). A linha MC marca a frequência da rede e o traço por baixo a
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

## Como fazer

**Contactos:** `B` procura pelo nome ou pelo início da chave, `T` filtra por tipo, `S` muda a ordenação e `A` envia o seu
advert. No contacto escolhido pode marcá-lo como favorito, repor o caminho
(volta a procurar por inundação) ou removê-lo. O caminho aparece como
"inundação", "direto" ou a lista de repetidores (por exemplo `Mons › Sint`).

**Mensagem direta:** escolha o contacto, escreva e carregue em Enter. O estado
muda de *enviada* para *retransmitida* e depois para *entregue · 1,2 s* quando
chega a confirmação. Sem confirmação, o T-Deck tenta 3 vezes; a última vai por
inundação. Se nenhuma resultar, fica *sem ACK*.

**Canais:** além do canal *Public*, pode criar:

- canais `#hashtag`: a chave sai do nome, por isso quem souber o nome entra;
- canais privados, com chave aleatória, para partilhar só com quem quiser.

Em **Configuração › Canais**, clique num canal para escrever o nome (começado
por `#` para um canal hashtag). A tecla **Espaço** liga e desliga o canal.

Num canal não há confirmação. O T-Deck conta quantos repetidores ecoaram a
mensagem.

**Encontrar canais:** o separador *Canais* lista cada canal de grupo que se
ouve no ar. Cada pacote só traz um código de 1 byte (por exemplo `D6`). O
T-Deck tenta dar-lhe nome com os canais que já tem, com o *Public* e com uma
lista de `#hashtags` comuns. Só mostra um nome quando consegue decifrar a
mensagem com ele, por isso não há nomes falsos.

- **adicionado**: já está nas suas definições. `OK` abre a conversa.
- **adicionar**: o nome foi descoberto. `OK` junta-o no primeiro lugar livre e
  abre a conversa.
- **privado**: ouve-se, mas sem a chave não se lê nem se sabe o nome. Peça a
  chave a quem usa o canal.

`B` procura um nome: escreva-o (com ou sem `#`) e carregue em Enter. Se o canal
já foi ouvido, fica escolhido na lista. Se ainda não, um segundo Enter junta-o
na mesma. Para testar mais nomes de forma automática, ponha-os no cartão em
`/fielddeck/meshcore/hashtags.txt`, um por linha.

**Repetidores e rooms:** em *Repetidores*, escolha um e entre com a
palavra-passe (vazia para entrar como convidado). Pode pedir o estado: bateria,
ruído, tempo de emissão, pacotes e duplicados. As rooms abrem-se daqui e
funcionam como uma conversa.

**Som:** avisos por canal, para diretas e para rooms. Em *Mensagens*, `M` ou um
toque longo liga e desliga o som da conversa.

**App no telemóvel:** em **Configuração › App MeshCore no telemóvel
(Companion) › Bluetooth**, ligue o Bluetooth. Na app MeshCore procure `MeshCore-<nome do nó>`
e emparelhe com o PIN de 6 dígitos que aparece no T-Deck. A chave privada nunca
sai do T-Deck.

Cada app tem o seu PIN: o do M-Powered não serve no MeshCore. O PIN fica no ecrã
enquanto emparelha, e um PIN errado é assinalado. Se falhar várias vezes, o T-Deck
espera mais entre tentativas: elimine-o na lista Bluetooth do telemóvel e volte a
emparelhar.

**Memória de definições:** todas as apps partilham uma pequena memória interna para
as definições e os emparelhamentos. **Configuração › Sistema** mostra quanto está
livre. Se usou o projeto quando se chamava MeshDeck, **Limpar restos do MeshDeck**
apaga essas definições e chaves antigas.

## A hora

O MeshCore precisa de uma hora certa para as mensagens. Com GPS, a hora vem
dele. Sem GPS, o T-Deck começa na data da versão do firmware e adota a hora
mais recente dos adverts que ouvir.

## O que fica guardado

- Na memória do T-Deck: a identidade (chave) e as definições.
- Na pasta `/fielddeck/meshcore/` do cartão: os contactos (`contacts.bin`), o
  último sinal e caminho de cada um (`heard.bin`) e as mensagens. Tudo se repõe
  ao ligar.

## Problemas

| | O que fazer |
|---|---|
| não aparece nenhum contacto | confirme o preset de rádio; envie o seu advert (`A`) e espere alguns minutos |
| a mensagem direta fica *sem ACK* | o caminho pode ter mudado: reponha o caminho do contacto e tente de novo |
| não consigo entrar num repetidor | confirme a palavra-passe; sem ela, entre como convidado |
| `Sem cartão SD` | os contactos ficam só até desligar; use um cartão FAT32 até 32 GB |
