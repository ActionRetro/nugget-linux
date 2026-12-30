# The Lisa's BusyBox, slimmer (lisa/mkrootfs.sh; LISA_FULLBB=1 leaves these
# in, for the older tests that use them): the shell's tools a person at
# the prompt might want, but nothing the system runs -- the desktop runs
# sh and more; the rc, head. Its root is RAM: each KB here is one an app
# doesn't get (2026-12-29: LisaQuest and Solitaire short by a few pages).
# NugEdit is the Lisa's editor.
# CONFIG_VI is not set
# CONFIG_SED is not set
# CONFIG_STTY is not set
# CONFIG_TOP is not set
# CONFIG_EXPR is not set
# CONFIG_SORT is not set
# CONFIG_XARGS is not set
# CONFIG_DU is not set
# CONFIG_TR is not set
# CONFIG_CUT is not set
# CONFIG_SEQ is not set
# CONFIG_TEE is not set
# CONFIG_UNIQ is not set
# CONFIG_CMP is not set
# CONFIG_TTYSIZE is not set
# dmesg: the Lisa's kernel has no printk (LISA_VERBOSE=1 builds do: use
# LISA_FULLBB=1 with it)
# CONFIG_DMESG is not set
