import React from 'react';
import { useMutation } from '@tanstack/react-query';
import { screenFlowApi, errorText } from '../../lib/screen-flow-api.ts';
import type { SceneSource } from '../../../../shared/scene-editor.ts';

type Point = { x: number; y: number };
type Rect = Point & { width: number; height: number };
type Gesture = { start: Point; origin: Point | null; before: Rect | null };
const clamp = (n: number, limit: number) => Math.max(0, Math.min(limit, n));

export function RegionAdjustment({ pid, lid, source, name, disabled, saved, revision, onApply }: {
  pid: string; lid: string; source: SceneSource; name: string; disabled: boolean; saved: boolean; revision: number;
  onApply: (image: string, width: number, height: number) => boolean;
}) {
  const [image,setImage] = React.useState<HTMLImageElement | null>(null);
  const [rect,setRect] = React.useState<Rect | null>(null);
  const [to,setTo] = React.useState<Point | null>(null);
  const [note,setNote] = React.useState('');
  const [error,setError] = React.useState('');
  const canvas = React.useRef<HTMLCanvasElement>(null);
  const gesture = React.useRef<Gesture | null>(null);
  const send = useMutation({ mutationFn: (message: string) => screenFlowApi.ccSend(pid, { target_kind:'layout', target_id:lid, note:message }) });
  React.useEffect(() => {
    const img = new Image();
    img.onload = () => {
      if (img.width * img.height > 16777216) setError('画像が大きすぎます。縮小して取り込んでください。');
      else setImage(img);
    };
    img.onerror = () => setError('画像を開けませんでした。');
    img.src = source.image!;
    return () => { img.onload = img.onerror = null; };
  },[source.image]);
  React.useLayoutEffect(() => {
    const ctx = canvas.current?.getContext('2d');
    if (!ctx || !image) return;
    ctx.clearRect(0,0,image.width,image.height);
    ctx.drawImage(image,0,0);
    if (rect && to) {
      ctx.clearRect(rect.x,rect.y,rect.width,rect.height);
      ctx.drawImage(image,rect.x,rect.y,rect.width,rect.height,to.x,to.y,rect.width,rect.height);
    }
  },[image,rect,to]);
  const point = (event: React.PointerEvent<HTMLCanvasElement>): Point => {
    const bounds = event.currentTarget.getBoundingClientRect();
    return { x: clamp(Math.round((event.clientX-bounds.left)*image!.width/bounds.width),image!.width),
      y: clamp(Math.round((event.clientY-bounds.top)*image!.height/bounds.height),image!.height) };
  };
  const box = rect && { ...rect, ...to };
  return <section><h4>{name}</h4><p>画像をドラッグして範囲を選び、選んだ部分をドラッグして移動します。</p>
    {error && <p role="alert">{error}</p>}
    {image && <div className="region-stage" style={{width:image.width}}>
      <canvas ref={canvas} width={image.width} height={image.height} aria-label="部分調整する画像"
        onPointerDown={e => {
          if (disabled || !e.isPrimary || e.button !== 0) return;
          const p = point(e);
          const inside = box && p.x >= box.x && p.x < box.x+box.width && p.y >= box.y && p.y < box.y+box.height;
          gesture.current = { start:p, origin:inside && box ? {x:box.x,y:box.y} : null, before:rect };
          if (!inside) { setRect(null); setTo(null); }
          e.currentTarget.setPointerCapture(e.pointerId);
        }}
        onPointerMove={e => {
          const g = gesture.current;
          if (!g || !e.isPrimary || disabled) return;
          const p = point(e);
          if (g.origin && g.before) setTo({ x:clamp(g.origin.x+p.x-g.start.x,image.width-g.before.width),
            y:clamp(g.origin.y+p.y-g.start.y,image.height-g.before.height) });
          else {
            const width = Math.abs(p.x-g.start.x), height = Math.abs(p.y-g.start.y);
            setRect(width && height ? {x:Math.min(p.x,g.start.x),y:Math.min(p.y,g.start.y),width,height} : null);
          }
        }}
        onLostPointerCapture={() => { gesture.current = null; }}/>
      {box && <span className="region-outline" style={{left:box.x/image.width*100+'%',top:box.y/image.height*100+'%',
        width:box.width/image.width*100+'%',height:box.height/image.height*100+'%'}}/>}
    </div>}
    <fieldset disabled={disabled || send.isPending || !rect}>
      <button onClick={() => {setRect(null); setTo(null);}}>選び直す</button>
      <button disabled={!to || !image} onClick={() => {
        if (canvas.current && image && onApply(canvas.current.toDataURL('image/webp',0.95),image.width,image.height)) {
          setRect(null); setTo(null);
        }
      }}>移動した案を別の画面に追加</button>
      <label className="simple-field">選んだ部分の修正指示<textarea maxLength={3000} value={note} onChange={e => setNote(e.target.value)}/></label>
      <button disabled={!saved || !note.trim()} onClick={() => {
        if (!rect || !image) return;
        send.mutate(['シーン画像の部分調整', '画面: '+name, '保存版: '+revision,
          '画像参照: /api/projects/'+pid+'/layouts/'+lid+'/scene-editor (document.sources 内の sourceId)',
          'frameId: '+source.frameId, 'sourceId: '+source.id, '元画像サイズ: '+image.width+'×'+image.height,
          '左上原点のピクセル範囲: '+JSON.stringify(rect), to && '移動先: '+JSON.stringify(to),note.trim()].filter(Boolean).join('\n'));
      }}>修正指示をCcに送る</button>
    </fieldset>
    {!saved && <p>修正指示を送るには、先にシーンを保存してください。</p>}
    {send.isError && <p role="alert">送信できませんでした。{errorText(send.error)}</p>}
    {send.isSuccess && <p role="status">修正指示を送りました（受付番号 {send.data.link.ccId}）。</p>}
  </section>;
}
