import React from 'react';
import { useQuery } from '@tanstack/react-query';
import { visualApi } from '../../lib/project-visuals-api.ts';

async function grabWindow(): Promise<string> {
  const stream = await navigator.mediaDevices.getDisplayMedia({ video:true, audio:false });
  const video = document.createElement('video');
  try {
    video.muted = true;
    video.srcObject = stream;
    await video.play();
    const canvas = document.createElement('canvas');
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    if (!canvas.width || !canvas.height) throw new Error('ゲーム画面を読み取れませんでした。');
    const ctx = canvas.getContext('2d');
    if (!ctx) throw new Error('画像を作成できませんでした。');
    ctx.drawImage(video,0,0);
    return canvas.toDataURL('image/webp',0.9);
  } finally {
    stream.getTracks().forEach(track => track.stop());
    video.srcObject = null;
  }
}

export function GameCapture({pid, disabled, onApply}: {
  pid:string; disabled:boolean; onApply:(image:string,width:number,height:number,name:string)=>boolean;
}) {
  const visuals = useQuery({queryKey:['scene-screenshots',pid],queryFn:()=>visualApi.list(pid)});
  const latest = React.useRef({ disabled, onApply });
  React.useLayoutEffect(() => { latest.current = { disabled, onApply }; });
  React.useEffect(() => () => { latest.current.disabled = true; }, []);
  const [busy,setBusy] = React.useState(false);
  const [error,setError] = React.useState('');
  const importImage = async (read:()=>Promise<string>,name:string) => {
    setBusy(true); setError('');
    try {
      const data = await read();
      const img = new Image();
      img.src = data;
      await img.decode();
      if (latest.current.disabled) throw new Error('画面を保存中です。保存後に取り込み直してください。');
      latest.current.onApply(data,img.naturalWidth,img.naturalHeight,name);
    } catch(e) {setError(e instanceof Error ? e.message : '画像を取得できませんでした。');}
    finally {setBusy(false);}
  };
  return <fieldset disabled={disabled || busy}><legend>ゲーム画面を取り込む</legend>
    {typeof navigator.mediaDevices?.getDisplayMedia === 'function' &&
      <button onClick={() => void importImage(grabWindow,'ゲーム画面')}>ゲームのウィンドウを選んで撮る</button>}
    {visuals.data?.items.filter(v=>v.kind === 'screenshot').map(v=><button key={v.id}
      onClick={()=>void importImage(async ()=>(await visualApi.get(pid,v.id)).visual.dataUrl,v.label)}>{v.label} を取り込む</button>)}
    {visuals.isError && <p role="alert">登録済みのゲーム画像を取得できませんでした。</p>}
    {busy && <p role="status">画像を取り込み中…</p>}
    {error && <p role="alert">{error}</p>}
  </fieldset>;
}
