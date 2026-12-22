s=open('sprites.py').read(); a=s.index("for k in('tang'"); b=s.index("def jm(t)"); s=s[:a]+s[b:]; s=s[:s.index("for i in(range(24)")]
s+="\nfor i in range(12): L=jelly(2*np.pi*i/12); [setattr(o,'location',(0,0,.52)) for o in L]; go('big',i,900,1500,2.2); clear(L)\n"
s=s.replace("cy.samples=24","cy.samples=8"); exec(s)
