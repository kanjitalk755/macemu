# Regression test for TimeToMacTime()/MacTimeToTime() in macos_util.cpp
# (BasiliskII and SheepShaver copies): `make check`
CXX ?= c++
ROOT = ../..
ZONES = UTC Europe/Berlin Europe/Amsterdam Europe/London America/New_York \
        America/Sao_Paulo Asia/Tokyo Asia/Kolkata Australia/Sydney Pacific/Auckland

all: test_b2 test_ss

extract_b2.inc extract_ss.inc: extract_%.inc: FORCE
	sed -n -e '/^uint32 TimeToMacTime/,/^}/p' -e '/^time_t MacTimeToTime/,/^}/p' \
	    $(ROOT)/$(if $(filter b2,$*),BasiliskII,SheepShaver)/src/macos_util.cpp > $@

test_b2 test_ss: test_%: test_timeconv.cpp extract_%.inc
	$(CXX) -O1 -o $@ -DEXTRACT='"extract_$*.inc"' test_timeconv.cpp

check: test_b2 test_ss
	@for z in $(ZONES); do ./test_b2 $$z && ./test_ss $$z || exit 1; done
	@echo "timeconv: all checks passed"

# On Windows (MinGW), zones come from TZ strings or the system setting
check-win: test_b2 test_ss
	@for z in "" GMT0BST EST5EDT; do ./test_b2 "$$z" && ./test_ss "$$z" || exit 1; done
	@echo "timeconv: all checks passed"

clean:
	rm -f test_b2 test_ss *.exe extract_*.inc

FORCE:
.PHONY: all check check-win clean FORCE
