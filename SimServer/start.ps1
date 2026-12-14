$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$simPython = Join-Path $PSScriptRoot '.venv/Scripts/python.exe'
if (-not (Test-Path -LiteralPath $simPython)) {
    python -m venv .venv
    if ($LASTEXITCODE -ne 0) { throw 'Python 가상 환경 생성 실패' }
}
& $simPython -m pip install -r (Join-Path $PSScriptRoot 'requirements.txt')
if ($LASTEXITCODE -ne 0) { throw '시뮬레이션 서버 의존성 설치 실패' }
& $simPython -m uvicorn api:app --host 127.0.0.1 --port 8000
