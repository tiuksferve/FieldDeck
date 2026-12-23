# Bibliotecas copiadas

Usadas só pelo firmware FieldDeck MeshCore (`pio run -e tdeck-meshcore`).

- **MeshCore/**: o núcleo do protocolo MeshCore (pacotes, identidades, cifra,
  encaminhamento) e a camada de chat (`helpers/BaseChatMesh`), copiados sem
  alterações de [meshcore-dev/MeshCore](https://github.com/meshcore-dev/MeshCore),
  commit `0ec908371c9e3e6c9244edff323990cfcf794a88`. Licença MIT (`MeshCore/LICENSE`).
- **ed25519/**: Ed25519 de Orson Peters, como vem no MeshCore. Licença zlib.

Usar o código oficial garante pacotes byte a byte iguais aos dos outros nós MeshCore.
Para actualizar: copiar os mesmos ficheiros de uma versão nova e correr
`make -C tests/host test`.
