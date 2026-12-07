# P7.4 — Teste local

`node tests/web_client/test_web.cjs` executa testes de lógica com DOM e API simulados. Não testa layout, TLS, autorização real, CORS nem o hardware. Não requer credenciais.

Para abrir a interface, execute `python -m http.server 8000 --bind 127.0.0.1 --directory 02_cloud_aws/web_client` na raiz do repositório e abra http://127.0.0.1:8000 no navegador. Preserve o config.js existente. Sem API P7.3 implantada, as consultas reais podem falhar. Para smartphone será necessário hospedar a interface e autorizar a origem no API Gateway.

A interface aceita token Bearer em memória, não o salva. Isso não substitui autorização real no API Gateway. Não habilitar POST público. A confirmação pela telemetria é observacional, sem ID de comando. Limites em RAM no firmware.
