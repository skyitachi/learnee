"""ESP32 语音玩具代理 · M1

只暴露 /asr：收 WAV，转调 DeepSeek ASR，回传文字。
API Key 只在这里的环境变量中，固件里没有任何密钥。

启动：
    export DEEPSEEK_API_KEY=sk-xxxx
    python app.py
"""

import os

import httpx
from fastapi import FastAPI, File, HTTPException, UploadFile

DEEPSEEK_API_KEY = os.environ.get("DEEPSEEK_API_KEY", "")
ASR_URL = "https://api.deepseek.com/v1/tools/asr"
MAX_AUDIO_BYTES = 8 * 1024 * 1024

app = FastAPI(title="ESP32 语音玩具代理", version="m1")


@app.get("/health")
async def health():
    return {
        "ok": bool(DEEPSEEK_API_KEY),
        "stage": "m1",
        "message": "API Key 已配置" if DEEPSEEK_API_KEY else "缺少 DEEPSEEK_API_KEY 环境变量",
    }


@app.post("/asr")
async def asr(file: UploadFile = File(...)):
    if not DEEPSEEK_API_KEY:
        raise HTTPException(status_code=500, detail="服务端未配置 DEEPSEEK_API_KEY")

    audio = await file.read()
    if not audio:
        raise HTTPException(status_code=400, detail="空的音频文件")
    if len(audio) > MAX_AUDIO_BYTES:
        raise HTTPException(status_code=413, detail="音频超过 8 MiB")

    try:
        async with httpx.AsyncClient(timeout=httpx.Timeout(60.0)) as client:
            upstream = await client.post(
                ASR_URL,
                headers={"Authorization": f"Bearer {DEEPSEEK_API_KEY}"},
                files={"file": ("speech.wav", audio, "audio/wav")},
            )
    except httpx.HTTPError as exc:
        raise HTTPException(status_code=502, detail=f"调用 DeepSeek 失败: {exc}") from exc

    if upstream.status_code != 200:
        raise HTTPException(
            status_code=502,
            detail=f"DeepSeek 返回 {upstream.status_code}: {upstream.text[:200]}",
        )

    payload = upstream.json()
    return {
        "text": payload.get("text", ""),
        "duration_ms": payload.get("duration_ms", 0),
        "request_id": payload.get("request_id"),
    }


if __name__ == "__main__":
    import uvicorn

    uvicorn.run(app, host="0.0.0.0", port=8000)
