// Only localize presentation. Never touch option values, profile enums, identifiers,
// event handlers or editable user text. translate="no" protects user-owned names.
export default function localizeDisplay({types:t}){
 const call=(e,p)=>{let flag;for(let q=p?.parentPath;q;q=q.parentPath){if(!q.isJSXElement())continue;const a=q.node.openingElement.attributes.find(a=>t.isJSXAttribute(a)&&['translate','data-translate'].includes(a.name.name));if(a&&t.isJSXExpressionContainer(a.value)){flag=a.value.expression;break}}
 return t.callExpression(t.identifier('__fiDisplay'),flag?[e,t.cloneNode(flag,true)]:[e]);};
 const skipped=p=>!!p.findParent(q=>q.isJSXElement()&&q.node.openingElement.attributes.some(a=>t.isJSXAttribute(a)&&['translate','data-translate'].includes(a.name.name)&&t.isStringLiteral(a.value)&&a.value.value==='no'));
 return {visitor:{Program:{enter(p,state){state.enabled=/[/\\]src[/\\]/.test(state.filename??'')&&!/[/\\](testing|locales)[/\\]|i18n\.|-test\./.test(state.filename??'');state.used=false},exit(p,state){if(state.used)p.unshiftContainer('body',t.importDeclaration([t.importSpecifier(t.identifier('__fiDisplay'),t.identifier('translateDisplay'))],t.stringLiteral('@/product/i18n')))}},
 JSXText(p,state){if(!state.enabled||skipped(p)||!p.node.value.trim())return;state.used=true;const lines=p.node.value.split(/\r\n|\n|\r/);let value='',last=0;lines.forEach((line,i)=>{if(/[^ \t]/.test(line))last=i});lines.forEach((line,i)=>{let s=line.replace(/\t/g,' ');if(i>0)s=s.replace(/^ +/,'');if(i<lines.length-1)s=s.replace(/ +$/,'');if(s)value+=s+(i!==last?' ':'')});p.replaceWith(t.jsxExpressionContainer(call(t.stringLiteral(value),p)))},
 JSXExpressionContainer:{exit(p,state){if(!state.enabled||skipped(p)||t.isJSXEmptyExpression(p.node.expression))return;const e=p.node.expression;if(t.isCallExpression(e)&&t.isIdentifier(e.callee,{name:'__fiDisplay'}))return;
 const parent=p.parentPath;
 if(parent.isJSXAttribute()){
  if(!['title','aria-label','placeholder','alt','label','description','help','eyebrow'].includes(parent.node.name.name))return;
  // Component label/help props are translated by their final DOM render, not twice.
  const opening=parent.parentPath;if(!['title','aria-label','placeholder','alt'].includes(parent.node.name.name)&&opening.isJSXOpeningElement()&&t.isJSXIdentifier(opening.node.name)&&/^[A-Z]/.test(opening.node.name.name))return;
 }else if(!parent.isJSXElement()&&!parent.isJSXFragment())return;
 // User profile names are data even when identical to a translated UI label.
 if(t.isMemberExpression(e)&&t.isIdentifier(e.property,{name:'name'})&&t.isMemberExpression(e.object)&&t.isIdentifier(e.object.property,{name:'draft'}))return;
 if(t.isCallExpression(e)&&t.isIdentifier(e.callee,{name:'verbatim'}))return;
 state.used=true;p.node.expression=call(e,p);
 }},
 JSXAttribute(p,state){if(!state.enabled||skipped(p)||!['title','aria-label','placeholder','alt','label'].includes(p.node.name.name)||!t.isStringLiteral(p.node.value))return;const opening=p.parentPath;if(p.node.name.name==='label'&&opening.isJSXOpeningElement()&&t.isJSXIdentifier(opening.node.name)&&/^[A-Z]/.test(opening.node.name.name))return;state.used=true;p.node.value=t.jsxExpressionContainer(call(p.node.value,p))},
 CallExpression:{exit(p,state){if(!state.enabled||!p.node.arguments.length)return;const c=p.node.callee;const dialog=t.isIdentifier(c)&&['confirm','alert','prompt'].includes(c.name)&&!p.scope.hasBinding(c.name)||t.isMemberExpression(c)&&t.isIdentifier(c.object,{name:'window'})&&t.isIdentifier(c.property)&&['confirm','alert','prompt'].includes(c.property.name);if(!dialog)return;const first=p.node.arguments[0];if(!t.isExpression(first)||t.isCallExpression(first)&&t.isIdentifier(first.callee,{name:'__fiDisplay'}))return;state.used=true;p.node.arguments[0]=call(first)}}
 }};
}

