/* Saves API keys in the system's protected storage: Windows Credential Manager.
 * or, on Linux, the keyring of the desktop (Secret Service). */
#ifndef KEYSTORE_H
#define KEYSTORE_H

#include <stdbool.h>
#include <stddef.h>

/* False on Linux without libsecret or a running keyring. The first call may take a moment. */
bool keystore_available(void);

/* address: "IP:port". server_name: the name the server had when the key was entered. */
bool keystore_save(const char *address, const char *server_name, const char *key);
/* Returns false if there is no key, or if it does not fit. Wipe the key after use. */
bool keystore_load(const char *address, char *server_name, size_t name_size, char *key, size_t key_size);
/* Also returns true if there was no key. */
bool keystore_delete(const char *address);

/* A plain memset of a buffer that is not read again can be optimized away. */
void keystore_wipe(char *buffer, size_t size);

#endif
