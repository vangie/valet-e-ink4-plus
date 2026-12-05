SIM_PORT ?= 8900

.PHONY: sim pages
sim:
	@printf 'Simulator: http://127.0.0.1:%s/\n' '$(SIM_PORT)'
	@python3 -m http.server '$(SIM_PORT)' --bind 127.0.0.1 --directory sim

pages:
	@rm -rf build-pages && mkdir -p build-pages
	@cp -R pages/. build-pages/
	@ln -sfn ../sim build-pages/sim
	@python3 tools/assets/build_official_sim.py build-pages/official-simulator.js
	@python3 tools/pages/fetch_firmware.py build-pages || echo '(没拿到固件：gh 未登录？刷写页的版本列表会是空的)'
	@printf 'Pages: http://127.0.0.1:%s/\n' '$(SIM_PORT)'
	@python3 -m http.server '$(SIM_PORT)' --bind 127.0.0.1 --directory build-pages
