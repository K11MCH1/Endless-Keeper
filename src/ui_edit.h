#ifndef EK_UI_EDIT_H
#define EK_UI_EDIT_H
#include "globals.h"
#include "bflib_inputctrl.h"
#ifdef __cplusplus
extern "C" {
#endif
enum UiEditFlags { EditText=0, EditNumber=1, EditSecret=2, EditButton=4, EditChat=8 };
TbBool ui_edit_test(void);
TbBool ui_chat_edit_test(void);
void ui_edit_end(void);
TbBool ui_edit_menu_open(void);
void ui_edit_context_at(int x, int y, int bottom);
TbBool ui_edit_all_selected(void);
void ui_edit_draw(void);
TbBool ui_edit_input(char *buf, size_t capacity, int flags);
void ui_edit_number(char *buf, size_t digits);
#ifdef __cplusplus
}
#endif
#endif
