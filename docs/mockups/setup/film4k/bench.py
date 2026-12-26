import sys,time; A=sys.argv[1:]; src_=open('../fin/fin.py').read(); src_=src_[:src_.index("os.makedirs(DR,exist_ok=True)\nfor j in JOBS")]; sys.argv=['fin.py','3840','../fin/bench','800:6']; exec(src_)
os.makedirs('../fin/bench',exist_ok=True); s.render.use_persistent_data=False; s.render.use_border=s.render.use_crop_to_border=True; s.render.border_min_x,s.render.border_max_x,s.render.border_min_y,s.render.border_max_y=.44,.64,.26,.42
at(800); LV and LV.pose(800); cy.samples=6; import threading
P0={k:getattr(cy,k) for k in('max_bounces','diffuse_bounces','glossy_bounces','transmission_bounces','transparent_max_bounces','use_light_tree','use_adaptive_sampling','use_guiding','light_sampling_threshold','texture_limit_render','caustics_reflective','use_denoising','sample_clamp_indirect','debug_use_compact_bvh','use_fast_gi')}; print(P0,'threads',s.render.threads_mode,s.render.threads,flush=True)
LM=[o for o in s.objects if o.type=='LIGHT' and o.data.type!='SUN']; EM=[m for m in bpy.data.materials if m.use_nodes and any((q.type=='EMISSION') or (q.type=='BSDF_PRINCIPLED' and q.inputs['Emission Strength'].default_value>0) for q in m.node_tree.nodes)]; E0={m.name:m.cycles.emission_sampling for m in EM}; print('lamps',[(o.name,round(o.data.energy)) for o in LM],'suns',[(o.name,o.data.energy) for o in s.objects if o.type=='LIGHT' and o.data.type=='SUN'],'glowing materials',len(EM),set(E0.values()),flush=True)
V=dict(ref=dict(S=60),base={},nomesh=dict(M=1),sunonly=dict(M=1,L=1,use_light_tree=False),suntree=dict(M=1,L=1),notree14=dict(S=14,use_light_tree=False),nm_notree=dict(M=1,use_light_tree=False))
for n in A or V:
    for k,v in P0.items(): setattr(cy,k,v)
    s.render.use_texture_cache=True; s.render.use_motion_blur=True; cy.samples=6
    for o in LM: o.hide_render=False
    for m in EM: m.cycles.emission_sampling=E0[m.name]
    for k,v in V[n].items():
        if k=='R': s.render.use_texture_cache=False
        elif k=='S': cy.samples=v
        elif k=='L': [setattr(o,'hide_render',True) for o in LM]
        elif k=='M': [setattr(m.cycles,'emission_sampling','NONE') for m in EM]
        elif k=='B': s.render.use_motion_blur=False
        else: setattr(cy,k,v)
    T=[]; s.render.filepath=f'../fin/bench/{n}.exr'; t=time.time(); bpy.ops.render.render(write_still=True); print('BENCH',n,round(time.time()-t,1),flush=True)
