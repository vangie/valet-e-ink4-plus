SIM_PORT ?= 8900

.PHONY: sim
sim:
	@printf 'Simulator: http://127.0.0.1:%s/\n' '$(SIM_PORT)'
	@python3 -m http.server '$(SIM_PORT)' --bind 127.0.0.1 --directory sim
