/* Uses the real system storage, under an address no server can have. */
#include "keystore.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            printf("FAILED line %d: %s\n", __LINE__, #x); \
            failures++; \
        } \
    } while (0)

int main(void)
{
    const char *address = "test.invalid:1";
    char name[128], key[257], small[4];

    if (!keystore_available()) {
        CHECK(!keystore_save(address, "pc", "secret"));
        CHECK(!keystore_load(address, name, sizeof(name), key, sizeof(key)));
        printf(failures ? "%d check(s) failed\n" : "Not available here\n", failures);
        return failures != 0;
    }

    CHECK(keystore_delete(address));
    CHECK(!keystore_load(address, name, sizeof(name), key, sizeof(key)));
    CHECK(!keystore_save(address, "pc", ""));

    CHECK(keystore_save(address, "會議室電腦", "first-key"));
    CHECK(keystore_load(address, name, sizeof(name), key, sizeof(key)));
    CHECK(strcmp(name, "會議室電腦") == 0 && strcmp(key, "first-key") == 0);
    CHECK(!keystore_load(address, name, sizeof(name), small, sizeof(small)));

    CHECK(keystore_save(address, "", "second")); /* replaces the first one */
    CHECK(keystore_load(address, name, sizeof(name), key, sizeof(key)));
    CHECK(name[0] == '\0' && strcmp(key, "second") == 0);
    CHECK(keystore_save(address, "two\nlines", "third"));
    CHECK(keystore_load(address, name, sizeof(name), key, sizeof(key)));
    CHECK(strcmp(name, "two\nlines") == 0 && strcmp(key, "third") == 0);
    CHECK(!keystore_load("test.invalid:2", name, sizeof(name), key, sizeof(key)));

    CHECK(keystore_delete(address));
    CHECK(!keystore_load(address, name, sizeof(name), key, sizeof(key)));
    CHECK(keystore_delete(address));

    strcpy(key, "secret");
    keystore_wipe(key, sizeof(key));
    for (size_t i = 0; i < sizeof(key); i++) CHECK(key[i] == 0);

    printf(failures ? "%d check(s) failed\n" : "All tests passed\n", failures);
    return failures != 0;
}
