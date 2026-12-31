# FieldDeck Voz (protótipo)

[← Manual](README.md)

## O que é

Mensagens de voz entre T-Decks, pelo rádio LoRa. Segura-se o trackball,
fala-se para o microfone do T-Deck e larga-se. A voz é comprimida com o
**Codec2** (700 a 3200 bit/s) e, ao largar, segue em pacotes LoRa **cifrados**.
Toca no altifalante dos outros T-Decks do grupo e fica guardada numa lista,
para ouvir outra vez. Também há um modo **em direto**, como num walkie-talkie.

> É um **protótipo**, incluído na versão beta. Já foi experimentado entre
> T-Decks e com o VoxDeck, mas o microfone, o volume, o ganho e o alcance ainda
> estão a ser afinados. Todos no grupo têm de ter a mesma versão.

## Como funciona

- **Ao falar**, o microfone grava a 16 kHz. O T-Deck converte o som para 8 kHz
  e comprime-o com o Codec2. Nada sai enquanto fala.
- **Ao largar**, a fala sai em pacotes cheios (até 255 bytes, ~1,5 s de voz
  cada). Entre pacotes há uma **pausa** pelo menos tão longa como o pacote, e
  antes de cada um o T-Deck **escuta o canal**: se outro nó estiver a emitir,
  espera que acabe (até 4 s). Assim os pacotes da rede Meshtastic e de outros
  nós continuam a passar.
- **Uma fala de 5 s** ocupa só ~0,7 s no ar a SF7 (4 pacotes), e sai toda em
  ~1,6 s com as pausas. Os outros ouvem-na quando chega toda.
- **Em direto** (*Configuração › Envio*): um pacote a cada ~1 s de voz,
  enquanto fala; os outros começam a ouvir passado ~1,5 s. Só dá em canais
  rápidos (SF7–SF9 com 250 kHz) e ocupa o canal sem pausas enquanto fala. Num
  canal lento, a fala vai gravada na mesma.
- **Intercalada**: na gravada, cada pacote leva tramas de toda a fala (a 1.ª,
  a 5.ª, a 9.ª…, com 4 pacotes). Um pacote perdido ouve-se como pequenos cortes
  espalhados, e a fala continua a perceber-se, em vez de faltar 1,5 s seguidos.
- **Confirmações**: quando uma fala acaba de chegar, cada T-Deck responde com
  um pacote curto, "ouvi". Na gravada, diz também que pacotes faltaram, e quem
  falou reenvia-os **uma vez**. Quem recebe espera por eles uns segundos antes de
  tocar. Quem falou vê no cartão quem a ouviu.
- **Pacotes perdidos** (que nem o reenvio trouxe) ficam em silêncio; o resto
  ouve-se. Na lista aparece a percentagem perdida.
- **Meio-duplex**: enquanto alguém fala, os outros esperam (o botão diz *Canal
  ocupado*).

## Primeiros passos

1. Em **Configuração › Identidade**, escreva o **nome** que os outros vão ver.
2. Em **Configuração › Cifra**, escolha a **senha do grupo**: *Gerar senha
   nova* cria uma forte (quatro grupos de quatro letras). Dite-a aos outros e
   confirme que todos veem a mesma **impressão da chave** (ex.: `3FA1 C2D0`).
3. Todos no grupo têm de usar o **mesmo perfil, SF, largura e codec**.
4. No separador **Falar**, segure o trackball e fale. Ou carregue em `Espaço`
   para começar e outra vez para acabar.

Os algarismos `1` a `5` mudam de separador fora dos campos de texto.

## Separadores

### 1. Falar
O botão grande no meio. Segure o **trackball** (ou o botão no ecrã tátil) para
falar e largue para enviar. Enquanto grava, o ecrã diz quanto tempo no ar a
fala vai ocupar e em quantos pacotes. A enviar, o botão conta os pacotes
(`2/3`). As barras dos lados mostram o nível do microfone (vermelho) ou da voz
que chega (azul). Por cima vêm a frequência, o SF, o codec
e o cadeado com a impressão da chave. Em baixo, o **tempo no ar da última
hora** e quanto ainda pode falar.

| Cor | Estado |
|---|---|
| verde | pronto para falar |
| vermelho | a gravar (ou a emitir, em direto) |
| laranja | a enviar, depois de largar |
| azul | a ouvir alguém |
| cinzento | não dá para falar agora (o motivo aparece por baixo) |

Na barra de cima, à direita, um indicador mostra o que o rádio está a fazer:

| Indicador | Quando aparece |
|---|---|
| **TX** (vermelho) | a gravar ou a enviar uma fala |
| **RX** (azul) | a chegar uma fala, ou chegou um pacote da Voz há menos de 1,5 s (também de outro grupo, com outra senha) |
| **SOS** (vermelho) | o modo de emergência está ligado (veja *Emergência*, abaixo) |
| **DUTY** (laranja) | acabou o tempo no ar da hora: não dá para falar até voltar a haver tempo (conta também as outras apps e o que se emitiu antes de desligar) |
| **LoRa!** (vermelho) | o rádio não arrancou |

Cada fala dura até **60 s**. Se o tempo no ar da hora acabar, a fala pára
sozinha e segue o que já disse.

**Emergência (`E`).** Para pedir ajuda quando talvez ninguém esteja a ouvir:
1. No Falar, prima `E`. O botão fica vermelho e diz **SOS**.
2. Segure e diga o que se passa e quem é (até **15 s**). Ao largar, a fala sai
   gravada e com a **posição do GPS** em todos os pacotes, mesmo com *Enviar a
   posição* desligado.
3. Depois repete-se sozinha a cada **5 minutos** (em *Configuração › Posição ›
   Emergência: repetir a cada*: 2, 5, 10, 15 ou 30 min), sempre com a posição de
   agora. O ecrã diz quantas vezes já saiu e quanto falta para a próxima.
4. `E` outra vez cancela.

Também se pode repetir uma fala sua já gravada (até 15 s, por exemplo uma
favorita preparada antes): nas Mensagens, escolha-a e prima `E`. Começa logo.

A emergência conta para o **duty cycle** como as outras falas e nunca passa do
limite: se não houver tempo no ar, espera e o ecrã diz quanto falta. A SF7 (1200 bit/s),
uma fala de 15 s ocupa ~2,3 s no ar: a cada 5 minutos são ~28 s por hora, menos
de um décimo dos 360 s do perfil de 10 %. A SF9 são ~87 s por hora. Entretanto
pode falar normalmente. Quem ouve recebe falas normais (com a posição, no Mapa).
A de emergência tem a marca **SOS** e não sai da lista. Não fica ligada depois
de desligar o T-Deck.

### 2. Mensagens
As últimas 24 falas, suas e dos outros, cada uma num cartão de três linhas:
1. quem falou e a hora;
2. quanto durou, o sinal (dBm e SNR) e o que se perdeu;
3. a **posição** de quem falou (latitude, longitude e altitude) e, à direita,
   uma **seta** que aponta para essa pessoa, com a **distância**. Nas suas falas,
   quando alguém confirmou, esta linha diz **quem a ouviu** e com que SNR (por
   exemplo "ouvida por Rui +6 dB · Ana −4 dB · 1 reenviado").

A posição só aparece se quem falou tiver *Enviar a posição* ligado e GPS com
fix. Se a fala não trouxe posição, aparece a última que chegou da mesma pessoa,
com a idade (por exemplo "12m"). A seta precisa do seu GPS: sem fix aparece
"sem GPS". Fica a verde quando quem falou está à sua frente (±15°, em
movimento).

Um ponto dourado marca as falas que ainda não ouviu. `OK` ouve ou pára, `Del`
duas vezes apaga, `R` volta ao Falar para responder e `M` mostra no **Mapa**
quem falou. `E` repete uma fala sua como emergência (veja *Falar*).

**Gerir as falas:**
- `F` (ou um toque longo na fala) marca ou desmarca a **favorita**, com uma
  estrela dourada. Uma favorita não sai da lista quando chegam falas novas, fica
  no cartão (`fav-NN.vfav`, mesmo com *Guardar no cartão* desligado) e volta à
  lista depois de desligar. Até 20 favoritas: sobram sempre 4 lugares para as
  novas. Sem cartão, só fica até desligar.
- `W` **exporta em WAV** (8 kHz, 16 bits, mono) para `/fielddeck/voz/`, com o
  mesmo nome do `.c2`. As tramas perdidas soam como ao ouvir. Uma fala de 60 s
  demora alguns segundos; a barra mostra quanto falta.
- `Del` duas vezes apaga a fala (e o ficheiro, se for favorita). Para apagar
  todas de uma vez: *Configuração › Som › Apagar as falas (ficam as favoritas)*,
  `OK` duas vezes.

**A seta e a bússola.** O T-Deck não tem bússola magnética: a direção vem do GPS
e só se sabe quando se anda (acima de 3 km/h). Em *Configuração › Posição ›
Bússola na seta*, como na Navegação das outras apps:
- **segue o rumo (GPS)** (por defeito): a andar, cima é para onde vai; parado,
  cima é o norte;
- **norte em cima**: cima é sempre o norte.

Com o norte em cima, um ponto vermelho no círculo da seta marca o norte.

### 3. Mapa
Quem falou, cada pessoa na última posição que mandou, e a sua posição (o ponto
azul). Usa o mesmo mapa que as outras apps: online pelo Wi-Fi e guardado
no cartão para usar sem rede (*Configuração › Mapa*, ver *Mapas* no manual do
FieldDeck). Sem mapa, mostra um radar com distâncias. As falas vão diretas
(não passam por repetidores), por isso aqui não há rotas. A cor fica azul-clara enquanto essa pessoa está a falar ou a tocar.

O cartão em cima mostra a pessoa escolhida: distância, direção, a idade da
posição e a hora da última fala. `OK` passa à pessoa seguinte, `Enter` ouve a
última fala dela, `R` vai ao Falar para responder, ↑↓ mudam o zoom e `0` volta
ao zoom automático. No ecrã tátil, arraste para mover o mapa, toque numa pessoa
para a escolher e outra vez para ouvir.

Só aparece quem tem *Enviar a posição* ligado.

### 4. Tempo no ar
Quanto tempo no ar gastou na última hora, quanto ainda pode falar e quanto
ocupa cada segundo de voz. A tabela compara os SF 7 a 12 com o codec atual:
alcance relativo (em espaço livre), percentagem do tempo no ar, minutos de voz
por hora e se dá para falar em direto. `OK` passa a usar o SF escolhido.

Em baixo, as barras mostram o tempo no ar de cada minuto da última hora, de
todas as apps (à direita, agora). A barra dourada é a mais antiga, a próxima a
sair da janela: o texto diz quanto se liberta e daqui a quanto tempo.

**SF sugerido.** Um ponto dourado marca na tabela o SF que o sinal permite, e
a linha de baixo diz "sugerido SF9 · pior SNR −4,5 dB". Conta o pior SNR da
última meia hora no SF atual: o das falas que ouviu e o das confirmações das
suas (o SNR com que os outros o ouviram). São precisas pelo menos 2 medidas. Se
o sinal tiver folga (8 dB ou mais acima do mínimo que esse SF descodifica), sugere
um SF mais baixo, que gasta menos tempo no ar. Se estiver no limite (menos de
3 dB), sugere um mais alto, com mais alcance. Entre os dois, o SF atual está bem e
não sugere nada. `OK` nessa linha muda o SF, mas **o grupo todo tem de mudar**:
combine com os outros antes. O mínimo é −7,5 dB no SF7 e desce 2,5 dB por SF, até
−20 dB no SF12.

**Onde mais se vê o duty cycle:**
- no *Falar*, a barra de baixo; e "até N s (tempo no ar)" quando já não dá
  para os 60 s;
- a gravar, perto do limite: "restam ~N s de voz nesta hora", a dourado nos
  últimos 10 s; a fala pára sozinha quando acabar;
- sem tempo: "volta daqui a X min" (para uma fala curta) e, se for bastante
  mais tarde, quando dá para 30 s;
- nas *Mensagens*, cada fala sua diz quanto tempo no ar gastou e que parte do
  limite da hora isso foi.

### 5. Configuração
Nome e indicativo, perfil do canal, SF, codec, potência, envio (gravada ou em
direto), confirmações, cifra e senha, posição, volume,
ganho do microfone, bip no fim de cada fala, tocar logo o que chega, guardar no
cartão, mapa online (Wi-Fi e estilo, comuns às apps), idioma, tema, fuso e ecrã.

**Confirmar as falas recebidas** (ligado por defeito): responde a cada fala
ouvida com um pacote curto (~50 ms no ar a SF7) e reenvia os pacotes que os
outros pediram das suas. Conta para o duty cycle. Desligado, não responde nem
reenvia, mas continua a ver quem ouviu as suas falas.

**Posição:**
- **Enviar a posição (GPS)**: está **desligado** por defeito. Ligado, na fala
  gravada a posição vai em todos os pacotes; em direto, no 1.º e depois a cada 4.
  Assim chega mesmo que se perca o primeiro. Ocupa 11 bytes, quase nada no ar. Só vai se o
  fix tiver menos de 2 minutos.
- **Bússola na seta**: *segue o rumo (GPS)* ou *norte em cima* (veja
  *Mensagens*).
- **Emergência: repetir a cada**: 2, 5 (por defeito), 10, 15 ou 30 minutos
  (veja *Falar › Emergência*).

Todos os T-Decks do grupo (e o VoxDeck) têm de ter esta versão: as versões
antigas não percebem os pacotes novos e deitam-nos fora. Esta versão ainda
percebe as falas das antigas (mas não lhes manda confirmações).

## Que frequência? E o duty cycle?

| Perfil | Frequência | Regras | Cifra |
|---|---|---|---|
| Europa 869,525 MHz · 10 % | 869,4–869,65 MHz, 250 kHz | 10 % por hora (360 s), até 500 mW | sim |
| Europa 868,3 MHz · 1 % | 868,0–868,6 MHz, 250 kHz | 1 % por hora (36 s), até 25 mW | sim |
| Radioamador 70 cm | 433,650 MHz, 125 kHz (ajustável) | sem duty cycle; indicativo em cada pacote | **não** (proibido em radioamador) |
| Personalizado | à escolha | o limite europeu da frequência | sim |

O tempo no ar **não se apaga ao desligar**: fica guardado no T-Deck e é o mesmo
para todas as apps do FieldDeck (o que se emitiu no M-Powered conta na Voz).
Com a hora do GPS, o tempo em que esteve desligado desconta-se. Sem GPS, o que
estava guardado conta como recente até o GPS acertar a hora.

Com **1200 bit/s a SF7 e 250 kHz**, 1 s de voz ocupa ~0,14 s no ar. Com 10 %
por hora dá para **~42 minutos de voz por hora**. Com 700 bit/s (700C) chega a
~72 minutos, com menos qualidade. A SF11 (o alcance do LongFast), 1 s de voz
ocupa ~1,5 s no ar: ~4 minutos de voz por hora. As confirmações e os reenvios
gastam um pouco mais.

| Fala de 5 s, 1200 bit/s, 250 kHz | SF7 | SF9 | SF11 | SF12 |
|---|---|---|---|---|
| Gravada (4 pacotes) | 0,7 s | 2,3 s | 7,7 s | 16,7 s |
| Em direto (5 pacotes) | 0,7 s | 2,3 s | 7,7 s | 16,6 s |
| Gravada, codec 700C (3 pacotes) | 0,5 s | 1,4 s | 4,9 s | 10,5 s |

A gravada gasta o mesmo que em direto: tem menos pacotes, mas todos levam o
nome (é o preço da intercalação). A grande diferença é deixar o canal livre
entre pacotes.

O perfil de 869,525 MHz partilha a banda com a rede Meshtastic europeia. A voz
usa outro SF e outra palavra de sincronismo, por isso os nós da rede não a
descodificam, mas ocupa o canal enquanto emite. Por isso o envio gravado é o
de defeito: escuta antes de cada pacote e deixa pausas. Mesmo assim, fale pouco.
O perfil de 868,3 MHz fica fora da rede, mas tem só 36 s por hora.

O perfil de radioamador precisa de licença e de um **T-Deck de 433 MHz** (o de
868 MHz tem a antena e o filtro afinados para 868). Escolha a frequência pelo
plano de bandas IARU da Região 1.

## A voz vai cifrada?

Sim, nos perfis europeus. Cada pacote vai em **AES-256-CCM**, com 4 bytes de
autenticação. A chave sai da senha do grupo (PBKDF2-HMAC-SHA256, 4096 voltas)
e nunca vai pelo ar. Quem não tem a senha não ouve nada, e um pacote alterado
ou forjado é deitado fora. O nome e a posição GPS de quem fala também vão
cifrados. Em claro vão só o id do T-Deck, o número da fala e a posição no fluxo
(precisos para juntar os pacotes).

Use uma senha forte: *Gerar senha nova* dá 80 bits. Uma palavra curta adivinha-se
depressa a partir de um pacote gravado.

Em radioamador a cifra fica desligada e cada pacote leva o indicativo, como a
lei pede. Se *Enviar a posição* estiver ligado, a posição também vai em claro.

## O que fica guardado

**Cartão** (`/fielddeck/voz/`): cada fala num ficheiro `.c2`
(`AAAAMMDD-HHMMSS-nome.c2`), no formato do Codec2. Ouve-se no PC com
`c2dec 1200 fala.c2 - | aplay -f S16_LE -r 8000`. O ficheiro `falas.csv`
tem uma linha por fala: o ficheiro, se foi enviada ou recebida, quem falou, a
posição (latitude, longitude e altitude, vazias se não veio), o codec e o sinal.
Abre-se numa folha de cálculo ou no QGIS.

As **favoritas** ficam em `fav-00.vfav` … `fav-19.vfav` (a fala inteira, com
quem, a hora, a posição e quem a ouviu) e voltam à lista no arranque. Os **WAV**
exportados (`W`) ficam ao lado dos `.c2` e abrem em qualquer leitor de áudio.

**Memória** do T-Deck: as definições, incluindo a senha (nunca no cartão).

## Problemas

- **"O microfone não responde"**: o ES7210 não respondeu no I2C (0x40). Dá
  para ouvir, não para falar.
- **"Defina a senha do grupo"**: sem senha não se emite (a não ser em
  radioamador).
- **"Sem tempo no ar"**: o duty cycle da hora acabou; o aviso diz quando volta.
  Passe para um SF mais baixo ou para o codec 700C para gastar menos.
- **Não se ouvem**: confirme a impressão da chave e que todos usam o mesmo
  perfil, SF, largura e codec. *Tempo no ar* mostra, em laranja, quantos
  pacotes chegaram de **outro grupo** (outra senha).
- Consola série (115200): `info`, `beep`, `reboot`, `launcher`.
