# Bundled libraries

- **MeshCore/**: the MeshCore protocol core (packets, identities, encryption,
  routing) and the chat layer (`helpers/BaseChatMesh`), copied unchanged from
  [meshcore-dev/MeshCore](https://github.com/meshcore-dev/MeshCore), commit
  `0ec908371c9e3e6c9244edff323990cfcf794a88`. MIT licence (`MeshCore/LICENSE`).
  Used by FieldDeck for MeshCore and FieldDeck Coverage.
- **ed25519/**: Ed25519 by Orson Peters, as shipped with MeshCore. zlib licence.
  Also used by the PKI direct messages of FieldDeck M-Powered.
- **es7210/**: the T-Deck microphone driver. See [es7210/README.md](es7210/README.md).

Using the official code keeps the packets byte-for-byte identical to those of
other MeshCore nodes. To update it, copy the same files from a newer version and
run `make -C tests/host test`.
