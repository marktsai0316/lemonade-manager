#include "keystore.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>
#else
#include <dlfcn.h>
#endif

#include <stdio.h>
#include <string.h>

void keystore_wipe(char *buffer, size_t size)
{
    volatile char *p = buffer;
    while (size--) *p++ = 0;
}

#ifdef _WIN32

static bool target_name(const char *address, wchar_t *out, int size)
{
    char name[96];
    int length = snprintf(name, sizeof(name), "LemonadeManager:%s", address);
    return length > 0 && length < (int)sizeof(name) &&
           MultiByteToWideChar(CP_UTF8, 0, name, -1, out, size) > 0;
}

bool keystore_available(void)
{
    return true;
}

bool keystore_save(const char *address, const char *server_name, const char *key)
{
    wchar_t target[96], user[CRED_MAX_USERNAME_LENGTH + 1];
    size_t length = strlen(key);
    if (length == 0 || length > CRED_MAX_CREDENTIAL_BLOB_SIZE || !target_name(address, target, 96) ||
        MultiByteToWideChar(CP_UTF8, 0, server_name, -1, user, CRED_MAX_USERNAME_LENGTH + 1) == 0)
        return false;

    CREDENTIALW credential = {0};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = target;
    credential.UserName = user;
    credential.CredentialBlob = (LPBYTE)key;
    credential.CredentialBlobSize = (DWORD)length;
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE; /* this user on this PC, does not roam */
    return CredWriteW(&credential, 0) != 0;
}

bool keystore_load(const char *address, char *server_name, size_t name_size, char *key, size_t key_size)
{
    wchar_t target[96];
    CREDENTIALW *credential;
    if (!target_name(address, target, 96) || !CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) return false;

    const wchar_t *user = credential->UserName ? credential->UserName : L"";
    size_t length = credential->CredentialBlobSize;
    bool ok = length > 0 && length < key_size &&
              WideCharToMultiByte(CP_UTF8, 0, user, -1, server_name, (int)name_size, NULL, NULL) > 0;
    if (ok) {
        memcpy(key, credential->CredentialBlob, length);
        key[length] = '\0';
    }
    SecureZeroMemory(credential->CredentialBlob, length);
    CredFree(credential);
    return ok;
}

bool keystore_delete(const char *address)
{
    wchar_t target[96];
    if (!target_name(address, target, 96)) return false;
    /* Windows keeps local and roaming entries separately. If another program (such as cmdkey) saved
     * this name as roaming, a plain delete removes one of them and the other returns later.
     * Overwriting each kind before deleting it removes both. */
    static const DWORD kinds[] = {CRED_PERSIST_LOCAL_MACHINE, CRED_PERSIST_ENTERPRISE};
    bool ok = true;
    for (int i = 0; i < 2; i++) {
        CREDENTIALW empty = {0};
        empty.Type = CRED_TYPE_GENERIC;
        empty.TargetName = target;
        empty.UserName = L"";
        empty.Persist = kinds[i];
        if (!CredWriteW(&empty, 0)) ok = false;
        if (!CredDeleteW(target, CRED_TYPE_GENERIC, 0) && GetLastError() != ERROR_NOT_FOUND) ok = false;
    }
    return ok;
}

#else

/* Uses the Secret Service of the desktop (GNOME Keyring, KWallet) through libsecret. The library is
 * loaded at run time, so the program also runs without it. The calls block while the desktop asks
 * the user to unlock the keyring. */

typedef struct error error_t;

/* SecretSchema in libsecret/secret-schema.h */
typedef struct {
    const char *name;
    int flags;
    struct {
        const char *name;
        int type; /* 0: string */
    } attributes[32];
    int reserved;
    void *reserved_pointers[7];
} schema_t;

/* GNOME Keyring does not find locked entries by schema name, so it would not ask to unlock them.
 * DONT_MATCH_NAME leaves the name out of searches; the attribute name is specific instead. */
enum { DONT_MATCH_NAME = 1 << 1 };
#define ADDRESS "lemonade_manager_address"
static const schema_t schema = {.name = "LemonadeManager", .flags = DONT_MATCH_NAME, .attributes = {{ADDRESS, 0}}};

static struct {
    void *(*get_service)(int flags, void *cancellable, error_t **error);
    int (*store)(const schema_t *, const char *collection, const char *label, const char *password,
                 void *cancellable, error_t **error, ...);
    char *(*lookup)(const schema_t *, void *cancellable, error_t **error, ...);
    void *(*search)(const schema_t *, int flags, void *cancellable, error_t **error, ...);
    int (*clear)(const schema_t *, void *cancellable, error_t **error, ...);
    void (*free_password)(char *password); /* also wipes it */
    void (*free_error)(error_t *error);
    void (*free_list)(void *list, void (*free_item)(void *));
    void (*unref)(void *object);
} secret;

/* Returns false if there was an error, and frees it. */
static bool succeeded(error_t *error)
{
    if (error == NULL) return true;
    secret.free_error(error);
    return false;
}

static bool connect_to_keyring(void)
{
    void *library = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
    if (library == NULL) return false;
    *(void **)&secret.get_service = dlsym(library, "secret_service_get_sync");
    *(void **)&secret.store = dlsym(library, "secret_password_store_sync");
    *(void **)&secret.lookup = dlsym(library, "secret_password_lookup_sync");
    *(void **)&secret.search = dlsym(library, "secret_password_search_sync");
    *(void **)&secret.clear = dlsym(library, "secret_password_clear_sync");
    *(void **)&secret.free_password = dlsym(library, "secret_password_free");
    *(void **)&secret.free_error = dlsym(library, "g_error_free");
    *(void **)&secret.free_list = dlsym(library, "g_list_free_full");
    *(void **)&secret.unref = dlsym(library, "g_object_unref");
    if (!secret.get_service || !secret.store || !secret.lookup || !secret.search || !secret.clear ||
        !secret.free_password || !secret.free_error || !secret.free_list || !secret.unref)
        return false;

    enum { OPEN_SESSION = 1 << 1 }; /* fails if no keyring is running */
    error_t *error = NULL;
    void *service = secret.get_service(OPEN_SESSION, NULL, &error);
    return succeeded(error) && service != NULL; /* kept for the life of the program */
}

bool keystore_available(void)
{
    static bool checked, available;
    if (!checked) {
        checked = true;
        available = connect_to_keyring();
    }
    return available;
}

/* The secret is "server name\nkey". Keys never contain a line break. */
bool keystore_save(const char *address, const char *server_name, const char *key)
{
    char label[96], value[1024];
    if (key[0] == '\0' || strchr(key, '\n') != NULL || !keystore_available()) return false;
    snprintf(label, sizeof(label), "LemonadeManager:%s", address);
    int length = snprintf(value, sizeof(value), "%s\n%s", server_name, key);
    error_t *error = NULL;
    bool ok = length > 0 && length < (int)sizeof(value) &&
              secret.store(&schema, NULL, label, value, NULL, &error, ADDRESS, address, (char *)NULL);
    keystore_wipe(value, sizeof(value));
    return succeeded(error) && ok;
}

bool keystore_load(const char *address, char *server_name, size_t name_size, char *key, size_t key_size)
{
    if (!keystore_available()) return false;
    error_t *error = NULL;
    char *value = secret.lookup(&schema, NULL, &error, ADDRESS, address, (char *)NULL);
    if (!succeeded(error) || value == NULL) return false;

    const char *separator = strrchr(value, '\n');
    bool ok = false;
    if (separator != NULL) {
        size_t name_length = (size_t)(separator - value), key_length = strlen(separator + 1);
        ok = key_length > 0 && key_length < key_size && name_length < name_size;
        if (ok) {
            memcpy(server_name, value, name_length);
            server_name[name_length] = '\0';
            memcpy(key, separator + 1, key_length + 1);
        }
    }
    secret.free_password(value);
    return ok;
}

bool keystore_delete(const char *address)
{
    if (!keystore_available()) return true;
    /* Clearing skips locked entries without an error, for example if the user did not unlock the
     * keyring. The search also finds those, so it shows whether the key is really gone. */
    enum { SEARCH_ALL = 1 << 1, SEARCH_UNLOCK = 1 << 2 };
    for (int cleared = 0; ; cleared = 1) {
        error_t *error = NULL;
        void *items = secret.search(&schema, SEARCH_ALL | SEARCH_UNLOCK, NULL, &error, ADDRESS, address, (char *)NULL);
        if (!succeeded(error)) return false;
        if (items == NULL) return true;
        secret.free_list(items, secret.unref);
        if (cleared) return false;
        secret.clear(&schema, NULL, &error, ADDRESS, address, (char *)NULL);
        if (!succeeded(error)) return false;
    }
}

#endif
