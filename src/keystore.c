#include "keystore.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>

#include <stdio.h>
#endif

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

bool keystore_available(void)
{
    return false;
}

bool keystore_save(const char *address, const char *server_name, const char *key)
{
    (void)address, (void)server_name, (void)key;
    return false;
}

bool keystore_load(const char *address, char *server_name, size_t name_size, char *key, size_t key_size)
{
    (void)address, (void)server_name, (void)name_size, (void)key, (void)key_size;
    return false;
}

bool keystore_delete(const char *address)
{
    (void)address;
    return true;
}

#endif
