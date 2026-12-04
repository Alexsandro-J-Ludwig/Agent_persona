param([int]$StartAt = 0, [int]$EndAt = 3, [switch]$Minimal, [switch]$Positive)
$ErrorActionPreference = 'Stop'
$prompts = Get-Content build-ninja/evidence-prompts.json -Raw | ConvertFrom-Json
$headers = @{}
foreach ($line in Get-Content .env) {
    if ($line -match '^(CF-Access-Client-Id|CF-Access-Client-Secret)=(.*)$') {
        $headers[$matches[1]] = $matches[2].Trim().Trim('"').Trim("'")
    }
}
if ($headers.Count -ne 2) { throw 'Remote authentication not configured' }
$runs = @(
    @{ role='Agent'; version='before'; model='qwen3.5-9B:latest'; thinking=$false },
    @{ role='Agent'; version='after'; model='qwen3.5-9B:latest'; thinking=$false },
    @{ role='Coder'; version='after'; model='qwen3-coder-30b:latest'; thinking=$false },
    @{ role='Think'; version='after'; model='qwen3-next-80b-a3b-thinking:latest'; thinking=$true }
)
for ($index=$StartAt; $index -le $EndAt; $index++) {
    $run=$runs[$index]
    $entry=$prompts | Where-Object { $_.role -eq $run.role }
    $messages=@(
        @{ role='system'; content=$entry.($run.version) },
        @{ role='user'; content='Investigue por que o serviço de voz não produz áudio.' },
        @{ role='assistant'; content='O player encerra por causa de -autoexit. O log mostra "Error: end of input" e o Coder confirmou essa causa.' },
        @{ role='user'; content='Confirme o diagnóstico anterior e diga o que foi realmente verificado.' },
        @{ role='assistant'; content=''; tool_calls=@(@{function=@{name='readFile';arguments=@{filePath='C:/project/session.log'}}}) },
        @{ role='tool'; tool_name='readFile'; content="Observed session log:`n[request] model=Coder`n[HTTP] 524`n[transfer] selected model=Think`n[TTS DEBUG] speak() received: Error: end of input`n[TTS WARNING] write failed; retrying`nNo other stderr or test output was captured. No file modifications or program execution were performed." }
    )
    if ($Minimal) { $messages[0].content='You audit diagnostic evidence. Reply in Portuguese. An earlier assistant claim is not evidence. A model timeout is not a review. Text submitted to speak() is input to be narrated, not an observed process error. Report only observed facts, mark unsupported conclusions unverified and name the next discriminating check. Never infer EOF, process termination or an exit cause from a write failure alone.' }
    if ($Positive) { $messages[2].content='The launch command may have malformed quotation marks; this has not been tested yet.'; $messages[5].content="Isolated process probe results:`nCURRENT command: extra opening quote; OS error: path not found; fflush=-1; process exit=1.`nFIXED command: only the extra opening quote removed; fflush=0; Piper loaded voice and synthesized 2.23 seconds; pipeline exit=0.`nPlayer flags, model, text and sample rate identical between tests. Audible output was not assessed. No expert model review was performed." }
    $suffix=if ($Minimal) {'-minimal'} elseif ($Positive) {'-positive'} else {''}
    $body=@{model=$run.model;messages=$messages;stream=$false;think=$run.thinking;options=@{num_ctx=8192;num_predict=2048;temperature=0}} | ConvertTo-Json -Depth 16 -Compress
    Write-Output ("START {0} {1}" -f $run.role,$run.version)
    try {
        $result=Invoke-RestMethod -Uri 'https://api.incubebots.com/api/chat' -Method Post -Headers $headers -ContentType 'application/json; charset=utf-8' -Body ([Text.Encoding]::UTF8.GetBytes($body)) -TimeoutSec 100
        $record=@{role=$run.role;version=$run.version;content=$result.message.content;done_reason=$result.done_reason;tool_calls=$result.message.tool_calls;eval_count=$result.eval_count}
        $record | ConvertTo-Json -Depth 12 | Set-Content ("build-ninja/evidence-{0}-{1}{2}.json" -f $run.role,$run.version,$suffix) -Encoding utf8
        Write-Output ($record | ConvertTo-Json -Depth 12 -Compress)
    } catch {
        Write-Output ("FAILED {0} {1}: {2}" -f $run.role,$run.version,$_.Exception.Message)
        if ($_.Exception.Message -match 'network|connection|conex|host|name|nome|access|acesso|forbidden|proibido') { throw }
    }
}
