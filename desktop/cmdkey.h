/*
 * A Command key's letter. The Plus keyboard's Command is Control to the
 * console, so Command-C reaches a program as the control character (3), not
 * as 'c' -- Command-[ as Escape (27), Command-] as 29 -- with the Control
 * modifier set; testing (FROGSURF_KEYS) sends the letter itself. Either way,
 * the letter, lower case.
 */
#ifndef CMDKEY_H
#define CMDKEY_H
static int cmd_letter(int ch)
{
	if (ch == 27)
		return '[';
	if (ch == 29)
		return ']';
	if (ch > 0 && ch < 27)
		return ch + 'a' - 1;
	return ch >= 'A' && ch <= 'Z' ? ch | 0x20 : ch;
}
#endif
