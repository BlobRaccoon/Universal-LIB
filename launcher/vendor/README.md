Vendored source:

- libadb-android 3.1.1, commit c849886ebc6d48e7b46d967e78a6bb65c90c3b74,
  https://github.com/MuntashirAkon/libadb-android, Apache-2.0 option.
  SslUtils.java creates a TLS context for each connection, avoiding reuse
  of a destroyed key. AdbConnection and stream classes fix missed open
  notifications and preserve buffered output when the peer closes a stream.
- spake2-java 3.0.0, commit 39dc3b803874bebbaf0237bc9d6bba2ea0b3f31b,
  https://github.com/MuntashirAkon/spake2-java, LGPL-3.0-or-later.

License texts are included alongside each library.
