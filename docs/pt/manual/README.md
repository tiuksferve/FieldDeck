# Manual do FieldDeck

[English](../../manual/README.md)

O FieldDeck é um conjunto de cinco aplicações para o **LILYGO T-Deck Plus**.
Cada uma transforma o T-Deck num aparelho completo, sem telemóvel nem
computador:

| App | Para que serve | Manual |
|---|---|---|
| **Meshtastic** | conversar e acompanhar uma rede Meshtastic | [meshtastic.md](meshtastic.md) |
| **MeshCore** | conversar numa rede MeshCore, com contactos, repetidores e rooms | [meshcore.md](meshcore.md) |
| **Cobertura** | medir até onde chegam as redes Meshtastic e MeshCore, e analisar o espectro | [cobertura.md](cobertura.md) |
| **Rádio** | ferramentas de radioamador: satélites, registo de QSOs, repetidores, DX cluster, CW | [radio.md](radio.md) |
| **Voz** (protótipo) | mensagens de voz cifradas entre T-Decks pelo LoRa, enviadas ao largar o botão (ou em direto) | [voz.md](voz.md) |

> Versão beta: algumas funções podem faltar e nem todas as situações foram
> testadas no aparelho.

## Antes de ligar

- **Ligue a antena LoRa antes de ligar o T-Deck.** Transmitir sem antena pode
  danificar o rádio. Isto vale para a Meshtastic, a MeshCore, a Cobertura e a
  Voz. A Rádio não usa o LoRa.
- Use um cartão microSD **até 32 GB, formatado em FAT32**. Cada app guarda os
  seus dados numa pasta própria, em `/fielddeck/`.

## Instalar e trocar de app

Há duas formas de instalar:

- **Uma app só**: grava-se por USB e o T-Deck arranca sempre nela.
- **Várias apps com o Launcher** ([bmorcelli/Launcher](https://github.com/bmorcelli/Launcher)):
  copie os ficheiros `FieldDeck-*.bin` para o cartão e escolha a app no menu do
  Launcher. Em cada app, *Configuração › Voltar ao Launcher* reinicia para o
  menu.

As apps não apagam os dados umas das outras: cada uma tem as suas definições
(na memória do T-Deck) e a sua pasta no cartão. Pode passar da Meshtastic para
a MeshCore e voltar sem perder nada.

## Mudar para português

As apps arrancam em inglês. Faça isto uma vez em cada app:

1. Abra o último separador, **Settings** (Configuração).
2. Em **System** (Sistema), escolha **Language** (Idioma) e carregue em OK.
   Escolha *Português* e carregue outra vez em OK.
3. No M-Powered e no MeshCore, termine com **Save & apply**, em *Actions*. As
   outras apps gravam logo.

Ao atualizar uma app, a língua que já tinha mantém-se. Os menus deste manual
aparecem com os nomes em português.

## Ao ligar

Aparece uma animação com o nome FieldDeck na cor da app, o nome da app e um
desenho que mostra o seu propósito. Em baixo ficam os créditos e, em letra
pequena, o que o T-Deck está a preparar (teclado, cartão, GPS, rádio…). Se uma
dessas linhas disser que algo falhou, veja a secção *Problemas* do manual da
app.

A animação dura cerca de 5 segundos. Quando o arranque termina, qualquer tecla
a salta.

## Comandos comuns a todas as apps

| Tecla | O que faz |
|---|---|
| carregar no trackball ~1 s | **travar**: apaga o ecrã e a luz do teclado. Travado (também depois do repouso), teclas, trackball a rolar e ecrã tátil não fazem nada; só um **clique no trackball** destrava. Só uma **mensagem direta** nova acorda o ecrã (Meshtastic e MeshCore), com um aviso animado: o envelope forma-se e aparece o nome de quem escreveu. Fica 8 s, ainda travado; o clique no trackball destrava e abre a conversa. As mensagens de canal só tocam o som (se estiver ligado). Na **Voz**, no separador *Falar*, segurar o trackball é para falar e não trava; uma fala que chega acende o ecrã |
| trackball ← → | separador anterior ou seguinte (pára no primeiro e no último). Enquanto rola para cima ou para baixo, os pequenos toques para o lado são ignorados |
| clique num valor das definições | entra no **ajuste**: o campo fica azul, ← → mudam o valor e outro clique confirma (↑ ↓ ou Backspace também saem). Assim um toque sem querer no trackball nunca muda nada |
| trackball ↑ ↓ | escolher na lista ou deslocar |
| clique no trackball | abrir, confirmar |
| Enter | enviar ou confirmar |
| Backspace | apagar; com o campo vazio, volta atrás |
| algarismos `1`…`9` e `0` | saltar para um separador (fora dos campos de texto); o `0` é o 10.º (a Configuração no M-Powered e no MeshCore), menos no mapa, onde é o zoom automático |
| clique enquanto escreve | acentos: `a` → `á` → `à` → `â` → `ã`, `c` → `ç`, `e` → `é` → `ê`… |
| `?` | **ajuda**: as teclas do ecrã em que está (fora dos campos de texto). Qualquer tecla, ou um toque em qualquer sítio do ecrã, fecha |

**Tema:** escuro por defeito. Para um ecrã claro, que se lê melhor ao sol,
escolha *Configuração › Sistema › Tema › claro* (em todas as apps; muda logo).

**Ecrã tátil** (pode desligar-se em *Configuração › Sistema*):

| Gesto | O que faz |
|---|---|
| tocar num ícone da barra de baixo | ir para esse separador |
| tocar no ⓘ ao lado do título | ajuda com as teclas do ecrã. Com a ajuda aberta, um toque em qualquer sítio fecha-a e não faz mais nada |
| tocar no aviso de baixo | fecha-o (um toque noutro sítio também o fecha e faz o que faria) |
| tocar no título | grelha com todos os separadores |
| `‹` antes do título | voltar atrás |
| deslizar para o lado | separador seguinte ou anterior. No mapa, o dedo desloca o mapa: para mudar de separador, deslize a partir da barra de cima, da de baixo ou da beira do ecrã |
| arrastar para cima ou para baixo | a lista segue o dedo, sem escolher nada; um deslize rápido continua a andar e um toque pára-a |
| arrastar dentro de uma conversa | as mensagens seguem o dedo da mesma forma. Pode escrever e enviar a partir daí, e uma mensagem nova não mexe no que está a ler |
| tocar numa linha | abrir; nas definições, escolher (os interruptores mudam logo) |
| no mapa: arrastar, pinça, duplo toque | deslocar e fazer zoom |

**Barra de cima:** o nome do separador com o ⓘ azul da ajuda; depois hora,
GPS (verde com posição, amarelo à procura), bateria, Bluetooth (cinzento à
espera, amarelo a emparelhar, azul com a app ligada) e mensagens por ler.
À direita pode aparecer um aviso do rádio: **LoRa!** (o rádio não arrancou),
**ESP** (a varrer o espectro) ou **DUTY**.

**DUTY: o tempo no ar da hora acabou.** Na Europa só se pode emitir uma parte de
cada hora (por exemplo 10 % nos 869,4–869,65 MHz). É o próprio rádio que obriga
a cumprir o limite, em todas as apps:
- as mensagens esperam na fila e saem quando voltar a haver tempo;
- a conta é a mesma para todas as apps;
- a hora é deslizante: a conta não volta a zero à hora certa. Cada emissão deixa
  de contar 60 minutos depois de sair, e o tempo volta aos poucos;
- a conta não se apaga ao desligar, ao reiniciar ou ao mudar de app;
- com a hora do GPS, o tempo em que esteve desligado desconta-se. Sem GPS,
  conta como recente até haver hora, e só envelhece com o T-Deck ligado.

**Onde ver o tempo no ar gasto:**

| App | Onde |
|---|---|
| M-Powered | *Métricas*, página 3 (Canal e airtime) |
| MeshCore | *Métricas*, página 5 (Tempo no ar), com cada minuto da última hora |
| Cobertura | *Medição*, a linha de baixo |
| Voz | *Falar* (barra de baixo) e *Tempo no ar* |

Mostra os segundos gastos e o limite, por exemplo *20 de 360 s*, quanto está
livre e quando se liberta a parte seguinte. O valor é o mesmo em todas as apps.

**Barra de baixo:** um ícone por separador, sempre à vista. O separador atual
fica numa pílula verde e as Mensagens têm um ponto vermelho quando há mensagens
por ler. As teclas de cada ecrã já não ocupam o fundo: estão na ajuda, no ⓘ ou
na tecla `?`.

**Listas em cartões:** os *Nós* (M-Powered) e os *Contactos* (MeshCore)
aparecem em cartões, dois por linha. ↑ ↓ percorre-os pela ordem de leitura (da
esquerda para a direita, linha a linha) e ← → continua a mudar de separador.

**Rolar as listas:** todas as listas deslizam suavemente. Com o trackball, a
lista acompanha a linha escolhida. Com o dedo, a lista segue o dedo e nenhuma
linha fica escolhida. Depois, tocar numa linha escolhe-a, e mexer no trackball
escolhe a primeira linha à vista. Quando há mais linhas, a seguinte aparece
cortada em baixo.

## Mapas

O mapa das apps (M-Powered, MeshCore, Cobertura e Voz) vem do OpenStreetMap
pelo Wi-Fi e fica guardado no cartão, para se usar depois sem rede.

1. Em *Configuração → Mapa*, ligue **Mapa online (Wi-Fi)**.
2. Escreva a **Rede Wi-Fi** e a **Palavra-passe**.
3. Abra o mapa e navegue: o que falta no ecrã descarrega-se em segundo plano e
   aparece ao fim de um momento. Ao mudar de zoom, o mesmo.

O que se viu fica em `/maps/osm` no cartão. Da próxima vez, mesmo no campo e
sem rede, o mapa já lá está. O Wi-Fi liga-se só quando falta algum mosaico e
desliga-se sozinho um minuto e meio depois.

**Tudo é comum às apps.** O mapa guardado, a rede Wi-Fi e o estilo servem em
todas as apps: configure numa e já está nas outras. O Rádio usa a mesma rede.

**Estilo do mapa:** *escuro* ou *claro*, sem depender do tema da app. Os dois
têm menos cor do que o OpenStreetMap, para se verem bem os nós e as rotas.

**Rotas:** o traceroute do M-Powered (tecla `M` no separador *Traceroute*), o
caminho de um contacto no MeshCore e a última sonda da Cobertura aparecem no
mapa salto a salto. A ida vai a verde vivo e a volta a verde escuro, cada uma
com o sinal (SNR) de cada salto. Onde falta a posição de um nó, a linha fica
tracejada.

Sem mapa online nem mosaicos no cartão, o mapa é um radar com anéis de
distância. Para zonas sem rede também pode preparar um pacote no PC e copiá-lo
para `/maps` (ferramentas `tools/vecmap.py` e `tools/maptiles.py`). Os pacotes
têm de vir de uma fonte que permita descarregar mosaicos em lote: o
openstreetmap.org não o permite.

Sugestões e problemas: ct7bra.radio@gmail.com.

---

As apps FieldDeck são independentes e não oficiais. Não são afiliadas nem
aprovadas pelos projetos Meshtastic ou MeshCore. Meshtastic® é uma marca
registada da Meshtastic LLC. Sem garantia: use por sua conta e risco.
