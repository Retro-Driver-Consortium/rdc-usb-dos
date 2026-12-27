CC = gcc
PYTHON ?= python3
WORK ?= ../../obj/win386/enhinput

.PHONY: check-enh-input
check-enh-input:
	$(PYTHON) -B enhinalt.py --cc "$(CC)" --work "$(WORK)"

XMS_WORK ?= ../../obj/win386/enhxms

.PHONY: check-enh-xms
check-enh-xms:
	$(PYTHON) -B enhxmsalt.py --cc "$(CC)" --work "$(XMS_WORK)"

POOL_WORK ?= ../../obj/win386/enhpool

.PHONY: check-enh-pool
check-enh-pool:
	$(PYTHON) -B enhpoolalt.py --cc "$(CC)" --work "$(POOL_WORK)"
