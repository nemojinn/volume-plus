/* Stands in for vise_core.dll: the mod asks it for the game's texts and messages. */
#include <string.h>
__declspec(dllexport) const void* table;
__declspec(dllexport) int vise_core_get_gameui_api(void* out, unsigned size)
{
    if (!table || size < *(const unsigned*)table)
        return 0;
    memcpy(out, table, *(const unsigned*)table);
    return 1;
}
